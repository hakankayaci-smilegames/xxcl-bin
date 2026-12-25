"""Per-game options and a bounded, read-only view of one XXCL process."""
from collections import deque
import re
import time

from PyQt6.QtCore import QPointF, QTimer, Qt
from PyQt6.QtGui import QColor, QLinearGradient, QPainter, QPainterPath, QPen, QSyntaxHighlighter
from PyQt6.QtWidgets import (QApplication, QCheckBox, QComboBox, QDialog, QFileDialog,
                             QFormLayout, QFrame, QGridLayout, QHBoxLayout, QLabel, QLineEdit, QMessageBox,
                             QPlainTextEdit, QPushButton, QSizePolicy, QSlider, QSpinBox,
                             QTabWidget, QVBoxLayout, QWidget)

TRACES = {"TRACE_APU": "Ses işlemcisi", "TRACE_GPU": "GPU komutları",
          "TRACE_DRAW": "Çizim hataları", "TRACE_USB": "Kumanda ve USB",
          "TRACE_KERNEL": "Çekirdek çağrıları", "TRACE_MEMORY": "Bellek kullanımı"}
PATHS = {"KEYMAP": "Tuş düzeni", "PAD_REPLAY": "Kumanda tekrarı", "CAPTURE_FRAME": "BMP dosyası"}
LIMITS = {"CAPTURE_FLIP": "İlk kare", "CAPTURE_DRAW": "İlk çizim", "CAPTURE_INTERVAL": "Kare aralığı"}
FLAGS = (*TRACES, "VP_AUDIO", "CAPTURE_NONBLACK")
BUFFERS = {"32": "32 ms   ·   Düşük gecikme", "64": "64 ms   ·   Dengeli",
           "96": "96 ms   ·   Kararlı", "120": "120 ms   ·   Geniş tampon"}


def valid_options(values):
    if not isinstance(values, dict):
        return False
    for key, value in values.items():
        if not isinstance(value, str) or "\0" in value:
            return False
        if key in PATHS or (key in FLAGS and value in ("0", "1")):
            continue
        if key == "AUDIO_BUFFER_MS" and value in BUFFERS:
            continue
        if key in (*LIMITS, "AUDIO_VOLUME") and re.fullmatch("[0-9]{1,9}", value):
            if int(value) <= (100 if key == "AUDIO_VOLUME" else 999999999):
                continue
        return False
    return True


def apply_options(env, values):
    # Several native trace switches test presence, including a value of "0".
    if not valid_options(values):
        raise ValueError("Geçersiz çalışma ayarları.")
    for key, value in values.items():
        name = "XXCL_" + key
        if not value:
            continue
        if (key in FLAGS and key != "VP_AUDIO" and value == "0"):
            env.remove(name)
        else:
            env.insert(name, value)


class Advanced(QDialog):
    def __init__(self, parent, options):
        super().__init__(parent)
        self.setWindowTitle("Gelişmiş ayarlar")
        self.resize(570, 418)
        outer = QVBoxLayout(self)
        outer.setContentsMargins(20, 18, 20, 18)
        outer.setSpacing(14)
        outer.addWidget(QLabel("Gelişmiş ayarlar", objectName="title"))
        tabs = QTabWidget()
        outer.addWidget(tabs)
        self.paths, self.limits, self.traces = {}, {}, {}

        def tab(title):
            page = QWidget()
            tabs.addTab(page, title)
            form = QFormLayout(page)
            form.setContentsMargins(18, 18, 18, 18)
            form.setSpacing(12)
            return form

        sound = tab("Ses")
        self.audio = QCheckBox("Oyun sesini aç")
        sound.addRow(self.audio)
        level = QHBoxLayout()
        self.volume = QSlider(Qt.Orientation.Horizontal)
        self.volume.setRange(0, 100)
        percent = QLabel("%0")
        percent.setMinimumWidth(48)
        self.volume.valueChanged.connect(lambda n: percent.setText(f"%{n}"))
        level.addWidget(self.volume)
        level.addWidget(percent)
        sound.addRow("Ses seviyesi", level)
        self.buffer = QComboBox()
        for key, name in BUFFERS.items():
            self.buffer.addItem(name, key)
        sound.addRow("Ses tamponu", self.buffer)
        self.audio.toggled.connect(self.buffer.setEnabled)
        self.audio.toggled.connect(self.volume.setEnabled)
        hint = QLabel("Ses kesiliyorsa tamponu artır. Büyük tampon, tuş ile ses arasındaki gecikmeyi artırır.",
                      objectName="muted")
        hint.setWordWrap(True)
        sound.addRow(hint)

        debug = tab("Tanılama")
        debug.addRow(QLabel("Ayrıntılı günlükler", objectName="heading"))
        grid = QGridLayout()
        for i, (key, name) in enumerate(TRACES.items()):
            flag = QCheckBox(name)
            flag.setToolTip("XXCL_" + key)
            grid.addWidget(flag, i // 2, i % 2)
            self.traces[key] = flag
        debug.addRow(grid)
        debug.addRow(QLabel("Yoğun kayıt, özellikle GPU ve ses işlemlerini yavaşlatabilir.", objectName="muted"))

        def path_row(form, key):
            edit = QLineEdit()
            edit.setClearButtonEnabled(True)
            edit.setPlaceholderText("Dosya seçilmedi")
            row = QHBoxLayout()
            row.addWidget(edit)
            browse = QPushButton("Göz at…")

            def select():
                if key == "CAPTURE_FRAME":
                    path, _ = QFileDialog.getSaveFileName(self, PATHS[key], edit.text(), "Bitmap (*.bmp)")
                else:
                    path, _ = QFileDialog.getOpenFileName(self, PATHS[key], edit.text())
                if path:
                    edit.setText(path)

            browse.clicked.connect(select)
            browse.setAutoDefault(False)
            row.addWidget(browse)
            form.addRow(PATHS[key], row)
            self.paths[key] = edit

        controls = tab("Girdi")
        path_row(controls, "KEYMAP")
        path_row(controls, "PAD_REPLAY")
        controls.addRow(QLabel("Tekrar dosyasında her satır süreyi (ms) ve tuş maskesini içerir.", objectName="muted"))
        capture = tab("Kare yakalama")
        path_row(capture, "CAPTURE_FRAME")
        for key, title in LIMITS.items():
            number = QSpinBox()
            number.setRange(0, 999999999)
            number.setSpecialValueText("Tek kare" if key == "CAPTURE_INTERVAL" else "Sınır yok")
            self.limits[key] = number
            capture.addRow(title, number)
        self.nonblack = QCheckBox("Siyah kareleri atla")
        capture.addRow(self.nonblack)
        capture.addRow(QLabel("Aralıklı kayıt diski doldurabilir. Durdurmak için dosya yolunu sil.", objectName="muted"))

        actions = QHBoxLayout()
        for caption, callback in (("Sıfırla", lambda: self.load({})), ("Vazgeç", self.reject),
                                  ("Kaydet", self.accept)):
            b = QPushButton(caption)
            b.clicked.connect(callback)
            actions.addWidget(b)
            if caption == "Sıfırla":
                actions.addStretch()
            if caption == "Kaydet":
                b.setObjectName("primary")
                b.setDefault(True)
        outer.addLayout(actions)
        self.load(options)

    def load(self, values):
        self.audio.setChecked(values.get("VP_AUDIO", "1") == "1")
        self.volume.setEnabled(self.audio.isChecked())
        self.buffer.setEnabled(self.audio.isChecked())
        self.volume.setValue(int(values.get("AUDIO_VOLUME", "80")))
        self.buffer.setCurrentIndex(self.buffer.findData(values.get("AUDIO_BUFFER_MS", "96")))
        for key, field in self.traces.items():
            field.setChecked(values.get(key) == "1")
        for key, field in self.paths.items():
            field.setText(values.get(key, ""))
        for key, field in self.limits.items():
            field.setValue(int(values.get(key, "0")))
        self.nonblack.setChecked(values.get("CAPTURE_NONBLACK") == "1")

    def options(self):
        values = {"VP_AUDIO": str(int(self.audio.isChecked())), "AUDIO_VOLUME": str(self.volume.value()),
                  "AUDIO_BUFFER_MS": self.buffer.currentData()}
        values.update({k: str(int(v.isChecked())) for k, v in self.traces.items()})
        values.update({k: v.text().strip() for k, v in self.paths.items()})
        values.update({k: str(v.value()) for k, v in self.limits.items()})
        values["CAPTURE_NONBLACK"] = str(int(self.nonblack.isChecked()))
        return values


class Graph(QFrame):
    def __init__(self, title, color, scale, unit):
        super().__init__(objectName="metric")
        self.color, self.scale, self.unit = QColor(color), scale, unit
        self.history = deque(maxlen=60)
        self.setMinimumHeight(116)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        stack = QVBoxLayout(self)
        stack.setContentsMargins(14, 10, 14, 46)
        stack.addWidget(QLabel(title, objectName="muted"))
        self.number = QLabel("—")
        self.number.setStyleSheet(f"font: bold 21px monospace; color: {color};")
        stack.addWidget(self.number)

    def push(self, n):
        self.history.append(n)
        self.number.setText(f"{n:.0f}{self.unit}")
        self.update()

    def paintEvent(self, event):
        super().paintEvent(event)
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        w, base = self.width() - 28, self.height() - 13
        p.setPen(QPen(QColor("#2a394a")))
        for y in (base, base - 16, base - 32):
            p.drawLine(14, y, w + 14, y)
        if not self.history:
            return
        scale = max(self.scale, max(self.history))
        line = QPainterPath()
        for i, n in enumerate(self.history):
            point = QPointF(w + 14 - (len(self.history) - 1 - i) * w / 59, base - n * 32 / scale)
            if i == 0:
                start = point.x()
                line.moveTo(point)
            else:
                line.lineTo(point)
        fill = QPainterPath(line)
        fill.lineTo(point.x(), base)
        fill.lineTo(start, base)
        gradient = QLinearGradient(0, base - 32, 0, base)
        tint = QColor(self.color)
        tint.setAlpha(76)
        gradient.setColorAt(0, tint)
        tint.setAlpha(0)
        gradient.setColorAt(1, tint)
        p.fillPath(fill, gradient)
        p.setPen(QPen(self.color, 1.8))
        p.drawPath(line)
        p.setBrush(self.color)
        p.drawEllipse(point, 2.2, 2.2)


STATS = re.compile(r"\[STATS\] fps=([0-9.]+) draws=(\d+) buffer=(\d+) peak=(\d+) underruns=(\d+) drops=(\d+) rate=(\d+)")
ANSI = re.compile(r"\x1b\[[0-9;]*m")


class LogColors(QSyntaxHighlighter):
    colors = {"[STATS]": "#88ebc8", "[NV2A]": "#8ac8ff", "[VIDEO]": "#8ac8ff",
              "[APU]": "#b5abff", "[AUDIO]": "#b5abff", "[USB]": "#ffc87f",
              "[CRASH]": "#ff8d95", "[UNIMPLEMENTED]": "#ff8d95"}

    def highlightBlock(self, text):
        if text.startswith("[") and (end := text.find("]", 1, 32)) > 0:
            self.setFormat(0, end + 1, QColor(self.colors.get(text[:end + 1], "#a9b7c6")))


class Session(QWidget):
    def __init__(self):
        super().__init__()
        self.pending = deque(maxlen=500)
        self.lines = deque(maxlen=2500)
        self.partial = b""
        self.timer = QTimer(self)
        self.timer.timeout.connect(self.flush)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(22, 16, 22, 14)
        layout.setSpacing(12)
        row = QHBoxLayout()
        self.name = QLabel(objectName="title")
        self.name.setTextFormat(Qt.TextFormat.PlainText)
        self.name.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
        self.indicator = QLabel(objectName="live")
        self.clock = QLabel(objectName="version")
        self.back = QPushButton("Kütüphaneye dön")
        row.addWidget(self.name, 1)
        row.addWidget(self.clock)
        row.addSpacing(10)
        row.addWidget(self.indicator)
        row.addWidget(self.back)
        layout.addLayout(row)
        row = QHBoxLayout()
        self.graphs = {}
        for key, title, color, scale, unit in (
                ("fps", "Oyun kare hızı", "#88ebc8", 60, " FPS"),
                ("draws", "Çizim çağrısı", "#8ac8ff", 100, " /sn"),
                ("buffer", "Ses tamponu", "#b5abff", 96, " ms"),
                ("peak", "Ses tepe düzeyi", "#ffc87f", 100, " %")):
            self.graphs[key] = Graph(title, color, scale, unit)
            row.addWidget(self.graphs[key], 1)
        layout.addLayout(row)
        self.details = QLabel(objectName="version")
        layout.addWidget(self.details)
        row = QHBoxLayout()
        row.addWidget(QLabel("›_   Oturum günlüğü", objectName="heading"))
        self.search = QLineEdit()
        self.search.setPlaceholderText("Satırları filtrele…")
        self.search.setClearButtonEnabled(True)
        self.search.textChanged.connect(self.refresh)
        row.addWidget(self.search, 1)
        self.freeze = QPushButton("Dondur")
        self.freeze.setToolTip("Günlük görünümünü dondur. Oyun ve veri akışı sürer.")
        self.freeze.setCheckable(True)
        self.freeze.toggled.connect(self.toggle)
        row.addWidget(self.freeze)
        copy = QPushButton("Kopyala")
        copy.clicked.connect(lambda: QApplication.clipboard().setText(self.console.toPlainText()))
        row.addWidget(copy)
        save = QPushButton("Kaydet…")
        save.clicked.connect(self.save)
        row.addWidget(save)
        layout.addLayout(row)
        self.console = QPlainTextEdit()
        self.colors = LogColors(self.console.document())
        self.console.setReadOnly(True)
        self.console.setMaximumBlockCount(self.lines.maxlen)
        self.console.setLineWrapMode(QPlainTextEdit.LineWrapMode.NoWrap)
        self.console.setAccessibleName("Oturum günlüğü")
        layout.addWidget(self.console, 1)

    def begin(self, title):
        self.pending.clear()
        self.lines.clear()
        self.partial = b""
        self.skipped = 0
        self.last_stats = -1
        self.search.clear()
        self.freeze.setChecked(False)
        self.console.clear()
        self.name.setText(title)
        self.details.setText("İlk ölçüm bekleniyor…")
        self.back.hide()
        self.indicator.setText("●  CANLI")
        self.clock.setText("00:00")
        for graph in self.graphs.values():
            graph.history.clear()
            graph.number.setText("—")
            graph.update()
        self.start = time.monotonic()
        self.timer.start(80)

    def feed(self, data):
        # Keep partial UTF-8 characters until the next line break.
        pieces = (self.partial + data).split(b"\n")
        self.partial = pieces.pop()[-8192:]
        for part in pieces:
            line = ANSI.sub("", part[:4096].decode("utf-8", "replace")).rstrip()
            if not line:
                continue
            if line.startswith("[STATS]"):
                match = STATS.fullmatch(line)
                if match and all(len(n) <= 12 for n in match.groups()):
                    try:
                        fps, draws, buffer, peak, empty, drops, rate = map(float, match.groups())
                    except ValueError:
                        continue
                    for key, n in zip(self.graphs, (fps, draws, buffer, 100 * peak / 32768)):
                        self.graphs[key].push(n)
                    self.details.setText(f"Son 30 sn   ·   Ses {rate:.0f} kare/sn   ·   "
                                         f"Tampon boşalması {empty:.0f}   ·   Atılan blok {drops:.0f}")
                    elapsed = int(time.monotonic() - self.start)
                    if elapsed == self.last_stats:
                        continue
                    self.last_stats = elapsed
                    line = (f"[STATS] {elapsed // 60:02}:{elapsed % 60:02}   {fps:.1f} FPS   "
                            f"{draws:.0f} çizim/sn   {buffer:.0f} ms tampon   "
                            f"%{100 * peak / 32768:.0f} tepe   {empty:.0f} kesinti   {drops:.0f} atılan blok")
            if len(self.pending) == self.pending.maxlen:
                self.skipped += 1
            self.pending.append(line)

    def flush(self):
        elapsed = int(time.monotonic() - self.start)
        self.clock.setText(f"{elapsed // 60:02}:{elapsed % 60:02}")
        if not self.pending:
            return
        batch = list(self.pending)
        self.pending.clear()
        if self.skipped:
            batch.insert(0, f"[XXCL] Yoğun akışta {self.skipped} satır atlandı.")
            self.skipped = 0
        self.lines.extend(batch)
        if self.freeze.isChecked():
            return
        if self.search.text():
            self.refresh()
            return
        self.console.appendPlainText("\n".join(batch))
        self.console.verticalScrollBar().setValue(self.console.verticalScrollBar().maximum())

    def refresh(self):
        needle = self.search.text().casefold()
        self.console.setPlainText("\n".join(x for x in self.lines if needle in x.casefold()))
        self.console.verticalScrollBar().setValue(self.console.verticalScrollBar().maximum())

    def toggle(self, frozen):
        self.freeze.setText("Sürdür" if frozen else "Dondur")
        if not frozen:
            self.refresh()

    def finish(self, code):
        self.timer.stop()
        self.feed(b"\n")
        self.flush()
        self.freeze.setChecked(False)
        self.back.show()
        self.back.setFocus()
        self.indicator.setText(f"HATA  {code}" if code else "BİTTİ")

    def save(self):
        path, _ = QFileDialog.getSaveFileName(self, "Görünen satırları kaydet", "xxcl.log")
        if path:
            try:
                with open(path, "w", encoding="utf-8") as file:
                    file.write(self.console.toPlainText() + "\n")
            except OSError as error:
                QMessageBox.warning(self, "Günlük kaydedilemedi", str(error))
