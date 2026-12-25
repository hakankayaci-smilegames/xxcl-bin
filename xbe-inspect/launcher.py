"""Optional desktop front end. Only the native XXCL binary reads or runs XBEs."""
from dataclasses import asdict, dataclass, field
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

try:
    from PyQt6.QtCore import QIODevice, QProcess, QProcessEnvironment, QSaveFile, QSize, Qt
    from PyQt6.QtGui import QColor, QIcon, QKeySequence, QPainter, QPen, QPixmap
    from PyQt6.QtWidgets import (QApplication, QCheckBox, QComboBox, QFileDialog, QFrame, QHBoxLayout,
                                QLabel, QLineEdit, QListWidget, QListWidgetItem, QMessageBox,
                                QPushButton, QSizePolicy, QStackedWidget, QVBoxLayout, QWidget)
except ImportError:
    sys.exit("Başlatıcı için PyQt6 gerekiyor (Debian/Ubuntu: sudo apt install python3-pyqt6). "
             "Komut satırından ./xxcl dosya.xbe --run kullanılabilir.")


from runtime_panel import Advanced, Session, apply_options, valid_options


def xdg(name, fallback):
    folder = Path(os.environ.get(name) or fallback).expanduser()
    return (folder if folder.is_absolute() else Path(fallback).expanduser()) / "xxcl"


RENDERERS = {"auto": "Otomatik", "accelerated": "Donanım hızlandırmalı", "software": "Yazılım"}


@dataclass
class Game:
    path: str
    title: str
    dvd: str = ""
    hdd: str = ""
    temporary: bool = False
    keyboard: bool = False
    renderer: str = "auto"
    runtime: dict = field(default_factory=dict)

    def __post_init__(self):
        if (not all(isinstance(v, str) and "\0" not in v for v in (self.path, self.title, self.dvd, self.hdd))
                or not Path(self.path).is_absolute() or not self.title
                or not valid_options(self.runtime)
                or not isinstance(self.renderer, str) or self.renderer not in RENDERERS
                or not isinstance(self.temporary, bool) or not isinstance(self.keyboard, bool)):
            raise ValueError("Geçersiz oyun kaydı.")

    @property
    def default_hdd(self):
        # Two titles named default.xbe must not share a save directory.
        key = sha256(os.fsencode(self.path)).hexdigest()[:16]
        return xdg("XDG_DATA_HOME", "~/.local/share") / "hdd" / key

    def arguments(self, scratch=None):
        dvd = Path(self.dvd).expanduser() if self.dvd else Path(self.path).parent
        if not dvd.is_absolute() or not dvd.is_dir():
            raise ValueError("Geçerli bir DVD klasörü seçin.")
        hdd = Path(scratch or self.hdd or self.default_hdd).expanduser()
        if not hdd.is_absolute():
            raise ValueError("Sanal disk için tam bir klasör yolu girin.")
        hdd.mkdir(parents=True, exist_ok=True)
        return [self.path, "--run", "--dvd-root", str(dvd), "--hdd-root", str(hdd),
                "--renderer", self.renderer]


def load_library(path):
    if not path.exists():
        return [], -1
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or data.get("version") != 1 or not isinstance(data.get("games"), list):
        raise ValueError("Oyun listesi biçimi desteklenmiyor.")
    games = [Game(**entry) for entry in data["games"]]
    selected = next((i for i, game in enumerate(games) if game.path == data.get("selected")), 0)
    return games, selected


def save_library(path, games, selected):
    data = {"version": 1, "games": [asdict(game) for game in games],
            "selected": games[selected].path if 0 <= selected < len(games) else None}
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = json.dumps(data, indent=2, ensure_ascii=False).encode()
    file = QSaveFile(str(path))
    if (not file.open(QIODevice.OpenModeFlag.WriteOnly)
            or file.write(payload) != len(payload) or not file.commit()):
        raise OSError(file.errorString())


def query(binary, *args):
    """Non-executing inspection only. Keep stderr and shell syntax out of game names."""
    result = subprocess.run([binary, *args], capture_output=True, timeout=5,
                            encoding="utf-8", errors="replace")
    if result.returncode and not (args[-1] == "--check-imports" and result.returncode == 2):
        raise ValueError(result.stderr.strip() or "XBE bilgileri okunamadı.")
    return result.stdout.strip()


STYLE = """
QWidget { color: #eef4f6; font-size: 14px; }
QWidget#launcher, QMessageBox, QDialog { background-color: #11171e; }
QFrame#bar, QFrame#side { background: #171f28; }
QFrame#bar { border-bottom: 1px solid #2a3542; }
QFrame#side { border-right: 1px solid #2a3542; }
QLabel#brand { font-size: 23px; font-weight: 800; letter-spacing: 1px; }
QLabel#version { color: #b2c0cd; font-family: monospace; font-size: 12px; }
QLabel#title { font-size: 25px; font-weight: 700; }
QLabel#muted, QPushButton#quiet { color: #acbac9; font-size: 13px; }
QLabel#heading { font-size: 13px; color: #bfccda; font-weight: 600; }
QComboBox, QLineEdit, QPushButton { min-height: 36px; padding: 0 13px; border-radius: 7px;
                         border: 1px solid #344151; background-color: #222d38; }
QLineEdit { background: #0e141b; padding: 0 10px; font-size: 13px; }
QPushButton { font-weight: 600; }
QPushButton#quiet { background: transparent; border-color: transparent; }
QPushButton:hover, QPushButton#quiet:hover { color: white; background: #303e4c; }
QPushButton#primary { color: #09271f; background: #86e7c3; border-color: #86e7c3;
                       padding: 0 28px; min-height: 40px; font-weight: 700; }
QPushButton#primary:hover { background: #a6f5d9; }
QPushButton:pressed { background: #14222c; }
QComboBox QAbstractItemView { background-color: #222d38; selection-background-color: #1c3b39; }
QComboBox:focus, QPushButton:focus, QPushButton#quiet:focus, QLineEdit:focus { border-color: #86e7c3; }
QPushButton#primary:focus { border: 2px solid white; }
QPushButton:disabled, QLineEdit:disabled, QPushButton#primary:disabled { color: #798796;
                              background-color: #1b242f; border-color: #26303a; }
QListWidget { background: transparent; border: none; outline: none; }
QListWidget::item { padding: 11px 8px; border: 1px solid transparent; border-radius: 7px; }
QListWidget::item:hover { background-color: #24303d; }
QListWidget::item:selected { color: #9beaca; background-color: #1c3b39; }
QListWidget:focus::item:selected { border-color: #65c3a4; }
QCheckBox { spacing: 9px; min-height: 25px; }
QCheckBox:focus { color: #9beaca; }
QTabWidget::pane { background: #171f28; border: 1px solid #314052; border-radius: 7px; }
QTabBar::tab { background: #171f28; color: #b2c0cd; padding: 10px 14px; }
QTabBar::tab:selected { background: #1c3b39; color: #9beaca; border-bottom: 2px solid #86e7c3; }
QSpinBox { padding: 4px 8px; background: #0e141b; border: 1px solid #344151; border-radius: 5px; }
QPlainTextEdit { background: #0a1017; color: #bbd8da; font: 13px monospace; padding: 12px;
                 border: 1px solid #2a394a; border-radius: 8px; selection-background-color: #276254; }
QPlainTextEdit QScrollBar:vertical { background: #111a24; width: 9px; }
QPlainTextEdit QScrollBar::handle:vertical { background: #456073; min-height: 22px; border-radius: 4px; }
QPlainTextEdit QScrollBar::add-line:vertical, QPlainTextEdit QScrollBar::sub-line:vertical { height: 0; }
QPlainTextEdit QScrollBar:horizontal { background: #111a24; height: 9px; }
QPlainTextEdit QScrollBar::handle:horizontal { background: #456073; min-width: 22px; border-radius: 4px; }
QPlainTextEdit QScrollBar::add-line:horizontal, QPlainTextEdit QScrollBar::sub-line:horizontal { width: 0; }
QPlainTextEdit QScrollBar::add-page, QPlainTextEdit QScrollBar::sub-page { background: transparent; }
QPlainTextEdit::corner { background: #111a24; }
QFrame#metric { background: #171f28; border: 1px solid #2c3a49; border-radius: 9px; }
QLabel#live { color: #86e7c3; font: bold 12px monospace; padding: 5px 9px;
              background-color: #173532; border-radius: 5px; }
QPushButton:checked { background: #334152; color: #ffc87f; }
QSlider::groove:horizontal { height: 5px; background: #344151; }
QSlider::sub-page:horizontal { background: #86e7c3; }
QSlider::handle:horizontal { background: #86e7c3; width: 14px; margin: -5px 0; border-radius: 7px; }
QToolTip { background: #2a3744; color: white; border: 1px solid #536578; padding: 4px; }
"""


def icon(disc=False):
    pixmap = QPixmap(96, 96)
    pixmap.fill(Qt.GlobalColor.transparent)
    p = QPainter(pixmap)
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    p.setPen(QPen(QColor("#86e7c3"), 6 if disc else 14, cap=Qt.PenCapStyle.FlatCap))
    if disc:
        p.drawEllipse(7, 7, 82, 82)
        p.drawEllipse(40, 40, 16, 16)
        p.drawArc(19, 19, 58, 58, 95 * 16, 70 * 16)
        p.drawArc(19, 19, 58, 58, 275 * 16, 70 * 16)
    else:
        p.drawLine(8, 80, 55, 16)
        p.drawLine(41, 80, 88, 16)
        p.drawLine(8, 16, 23, 36)
        p.drawLine(73, 60, 88, 80)
    p.end()
    return QIcon(pixmap)


def label(text, style=""):
    widget = QLabel(text, objectName=style)
    widget.setTextFormat(Qt.TextFormat.PlainText)
    return widget


def button(text, callback, style=""):
    widget = QPushButton(text, objectName=style)
    widget.clicked.connect(callback)
    widget.setCursor(Qt.CursorShape.PointingHandCursor)
    return widget


class Launcher(QWidget):
    def __init__(self, binary):
        super().__init__()
        self.binary = str(binary)
        self.library = xdg("XDG_CONFIG_HOME", "~/.config") / "library.json"
        self.games, selected = load_library(self.library)
        self.scratch = None
        self.child = QProcess(self)
        self.child.setProcessChannelMode(QProcess.ProcessChannelMode.MergedChannels)
        self.child.readyReadStandardOutput.connect(self.read_output)
        self.game_running = False
        self.child.finished.connect(self.finished)
        self.child.errorOccurred.connect(self.process_error)
        self.setWindowTitle("XXCL")
        self.setWindowIcon(icon())
        self.setObjectName("launcher")
        self.setStyleSheet(STYLE)
        self.setAcceptDrops(True)
        self.resize(960, 600)

        root = QVBoxLayout(self)
        root.setSpacing(0)
        root.setContentsMargins(0, 0, 0, 0)
        header = QFrame(objectName="bar")
        root.addWidget(header)
        bar = QHBoxLayout(header)
        bar.setContentsMargins(22, 14, 22, 14)
        mark = label("")
        mark.setPixmap(self.windowIcon().pixmap(32, 32))
        bar.addWidget(mark)
        bar.addWidget(label("XXCL", "brand"))
        self.version = label("", "version")
        self.version.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        bar.addSpacing(5)
        bar.addWidget(self.version)
        self.refresh_version()
        bar.addStretch()
        self.keys = button("Klavye", lambda: self.run(["--controls"]))
        bar.addWidget(self.keys)
        self.add = button("＋  Oyun ekle", self.choose_files)
        self.add.setShortcut(QKeySequence.StandardKey.Open)
        self.add.setToolTip("XBE dosyası seç  ·  Ctrl+O")
        bar.addWidget(self.add)

        self.pages = QStackedWidget()
        root.addWidget(self.pages, 1)
        empty = QWidget()
        prompt = QVBoxLayout(empty)
        prompt.setAlignment(Qt.AlignmentFlag.AlignCenter)
        art = label("")
        art.setPixmap(icon(True).pixmap(66, 66))
        for item in (art, label("Oyun kütüphanen boş", "title"),
                     label("Bir .xbe dosyası seç veya bu pencereye sürükle.", "muted")):
            prompt.addWidget(item, alignment=Qt.AlignmentFlag.AlignHCenter)
        prompt.addSpacing(14)
        self.first = button("＋  Oyun ekle", self.choose_files, "primary")
        self.first.setShortcut(QKeySequence.StandardKey.Open)
        prompt.addWidget(self.first, alignment=Qt.AlignmentFlag.AlignHCenter)
        self.pages.addWidget(empty)

        content = QWidget()
        self.pages.addWidget(content)
        self.session = Session()
        self.pages.addWidget(self.session)
        self.session.back.clicked.connect(self.return_to_library)
        body = QHBoxLayout(content)
        body.setContentsMargins(0, 0, 0, 0)
        body.setSpacing(0)
        sidebar = QFrame(objectName="side")
        body.addWidget(sidebar, 3)
        side = QVBoxLayout(sidebar)
        side.setContentsMargins(14, 22, 14, 12)
        self.count = label("", "heading")
        side.addWidget(self.count)
        self.list = QListWidget()
        self.list.setMinimumWidth(200)
        self.list.setIconSize(QSize(20, 20))
        self.list.setSpacing(2)
        self.list.currentRowChanged.connect(self.select)
        self.list.itemActivated.connect(self.play)
        side.addWidget(self.list)
        self.remove = button("Listeden kaldır", self.remove_game, "quiet")
        self.remove.setToolTip("Oyun dosyaları ve kayıtlar korunur.")
        side.addWidget(self.remove)

        detail = QVBoxLayout()
        detail.setSpacing(5)
        detail.setContentsMargins(28, 22, 28, 20)
        body.addLayout(detail, 7)
        self.title = label("", "title")
        self.path = label("", "muted")
        for field in (self.title, self.path):
            field.setSizePolicy(QSizePolicy.Policy.Ignored, QSizePolicy.Policy.Preferred)
            field.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
            detail.addWidget(field)
        detail.addSpacing(16)
        self.dvd = self.directory(detail, "DVD klasörü", "dvd")
        self.hdd = self.directory(detail, "Sanal disk (HDD)", "hdd")
        video = QHBoxLayout()
        video.addWidget(label("SDL çizicisi", "heading"))
        self.renderer = QComboBox()
        for mode, caption in RENDERERS.items():
            self.renderer.addItem(caption, mode)
        self.renderer.setToolTip("Yalnızca tamamlanan karelerin ekranda gösterilmesini değiştirir.")
        self.renderer.activated.connect(self.update_options)
        video.addWidget(self.renderer, 1)
        detail.addLayout(video)
        self.temporary = QCheckBox("Geçici HDD kullan (çıkışta silinir)")
        self.temporary.clicked.connect(self.update_options)
        detail.addWidget(self.temporary)
        self.keyboard = QCheckBox("Yalnızca klavye kullan")
        self.keyboard.clicked.connect(self.update_options)
        detail.addWidget(self.keyboard)
        detail.addStretch()
        actions = QHBoxLayout()
        self.check = button("İçe aktarmaları denetle", self.check_imports)
        self.check.setToolTip("XBE'yi çalıştırmadan eksik çekirdek işlevlerini listele.")
        actions.addWidget(self.check)
        self.advanced = button("Gelişmiş ayarlar", self.edit_advanced)
        actions.addWidget(self.advanced)
        actions.addStretch()
        self.start = button("▶   Başlat", self.play, "primary")
        actions.addWidget(self.start)
        detail.addLayout(actions)
        self.status = label("Yalnızca güvendiğin XBE dosyalarını çalıştır.", "muted")
        self.status.setContentsMargins(22, 9, 22, 12)
        root.addWidget(self.status)
        self.populate(selected)

    def refresh_version(self):
        self.version.setText("v" + query(self.binary, "--version").removeprefix("XXCL "))

    def directory(self, layout, caption, key):
        layout.addWidget(label(caption, "heading"))
        row = QHBoxLayout()
        row.setSpacing(8)
        edit = QLineEdit()
        edit.setClearButtonEnabled(True)
        edit.setAccessibleName(caption)
        edit.editingFinished.connect(self.update_options)
        row.addWidget(edit, 1)

        def browse():
            choice = QFileDialog.getExistingDirectory(self, caption, edit.text() or edit.placeholderText())
            if choice:
                edit.setText(choice)
                self.update_options()

        browse_button = button("Göz at…", browse)
        browse_button.setAccessibleName(caption + " seç")
        row.addWidget(browse_button)
        if key == "hdd":
            self.browse_hdd = browse_button
        layout.addLayout(row)
        layout.addSpacing(6)
        return edit

    def save(self):
        try:
            save_library(self.library, self.games, self.list.currentRow())
        except OSError as error:
            QMessageBox.warning(self, "Liste kaydedilemedi", str(error))

    def populate(self, selected):
        self.list.blockSignals(True)
        self.list.clear()
        disc = icon(True)
        for game in self.games:
            item = QListWidgetItem(disc, game.title)
            item.setToolTip(game.path)
            self.list.addItem(item)
        self.list.setCurrentRow(selected)
        self.list.blockSignals(False)
        self.pages.setCurrentIndex(int(bool(self.games)))
        self.add.setVisible(bool(self.games))
        self.count.setText(f"  Oyunlar   ·   {len(self.games)}")
        self.select(selected)
        (self.list if self.games else self.first).setFocus()

    def select(self, index):
        if index < 0:
            return
        game = self.games[index]
        for widget, value in ((self.title, game.title), (self.path, game.path)):
            widget.setToolTip(value)
        self.elide_text()
        for edit, value, default in ((self.dvd, game.dvd, Path(game.path).parent),
                                     (self.hdd, game.hdd, game.default_hdd)):
            edit.setText(value)
            edit.setPlaceholderText(str(default))
            edit.setToolTip("Varsayılan klasör için boş bırakın.\n" + str(default))
            edit.setCursorPosition(0)
        self.temporary.setChecked(game.temporary)
        self.keyboard.setChecked(game.keyboard)
        self.renderer.setCurrentIndex(self.renderer.findData(game.renderer))
        self.hdd.setEnabled(not game.temporary)
        self.browse_hdd.setEnabled(not game.temporary)
        available = Path(game.path).is_file()
        self.start.setEnabled(available)
        self.check.setEnabled(available)
        self.status.setText("Yalnızca güvendiğin XBE dosyalarını çalıştır." if available
                            else "XBE bulunamadı. Dosyayı geri yükle veya yeniden ekle.")

    def elide_text(self):
        for field in (self.title, self.path):
            field.setText(field.fontMetrics().elidedText(field.toolTip(), Qt.TextElideMode.ElideMiddle, field.width()))

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self.elide_text()

    def update_options(self):
        i = self.list.currentRow()
        if i < 0:
            return
        game = self.games[i]
        game.dvd, game.hdd = self.dvd.text(), self.hdd.text()
        game.temporary, game.keyboard = self.temporary.isChecked(), self.keyboard.isChecked()
        game.renderer = self.renderer.currentData()
        self.hdd.setEnabled(not game.temporary)
        self.browse_hdd.setEnabled(not game.temporary)
        self.save()

    def edit_advanced(self):
        game = self.games[self.list.currentRow()]
        dialog = Advanced(self, game.runtime)
        if dialog.exec():
            game.runtime = dialog.options()
            self.save()
        dialog.deleteLater()

    def return_to_library(self):
        self.pages.setCurrentIndex(int(bool(self.games)))
        self.list.setFocus()
        self.select(self.list.currentRow())

    def read_output(self):
        data = bytes(self.child.readAllStandardOutput())
        if self.game_running:
            self.session.feed(data)
        elif data and sys.stderr:
            sys.stderr.buffer.write(data)

    def choose_files(self):
        files, _ = QFileDialog.getOpenFileNames(self, "Oyun ekle", "", "Xbox (*.xbe *.XBE)")
        if files:
            self.add_files(files)

    def dragEnterEvent(self, event):
        if self.pages.isEnabled() and self.pages.currentWidget() != self.session and any(url.isLocalFile() for url in event.mimeData().urls()):
            event.acceptProposedAction()

    def dropEvent(self, event):
        if self.pages.isEnabled() and self.pages.currentWidget() != self.session:
            self.add_files([url.toLocalFile() for url in event.mimeData().urls() if url.isLocalFile()])
            event.acceptProposedAction()

    def add_files(self, files):
        selected = self.list.currentRow()
        errors = []
        for filename in files:
            try:
                path = Path(filename).resolve()
                if path.suffix.lower() != ".xbe" or not path.is_file():
                    raise ValueError("Bir .xbe dosyası seçin.")
                title = query(self.binary, "--title", str(path))
                selected = next((i for i, game in enumerate(self.games) if game.path == str(path)), len(self.games))
                if selected == len(self.games):
                    self.games.append(Game(str(path), title))
                else:
                    self.games[selected].title = title
            except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as error:
                errors.append(f"{Path(filename).name} — {error}")
        self.populate(selected)
        self.save()
        if errors:
            QMessageBox.warning(self, "Eklenemeyen dosyalar", "\n".join(errors))

    def remove_game(self):
        index = self.list.currentRow()
        if index >= 0:
            self.games.pop(index)
            self.populate(min(index, len(self.games) - 1))
            self.save()

    def check_imports(self):
        try:
            self.refresh_version()
            result = query(self.binary, self.games[self.list.currentRow()].path, "--check-imports")
            lines = result.splitlines()
            counts = lines.pop().split()
            report = f"{counts[3]} çekirdek çağrısından {counts[0]} tanesi eksik." if lines else (
                f"{counts[3]} çekirdek çağrısının tümü bulundu. Bu sonuç oyunun açılacağını garanti etmez.")
            box = QMessageBox(QMessageBox.Icon.Information, "İçe aktarmalar", report, parent=self)
            if lines:
                box.setDetailedText("\n".join(lines))
            box.exec()
        except (OSError, ValueError, subprocess.TimeoutExpired) as error:
            QMessageBox.warning(self, "Denetim başarısız", str(error))

    def play(self):
        if not self.start.isEnabled() or self.list.currentRow() < 0:
            return
        self.update_options()
        game = self.games[self.list.currentRow()]
        try:
            capture = game.runtime.get("CAPTURE_FRAME")
            if capture and not int(game.runtime.get("CAPTURE_INTERVAL", "0")) and Path(capture).exists():
                answer = QMessageBox.question(self, "Kare yakalama",
                                              f"Var olan dosyanın üzerine yazılsın mı?\n{capture}",
                                              QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
                                              QMessageBox.StandardButton.No)
                if answer != QMessageBox.StandardButton.Yes:
                    return
            title = query(self.binary, "--title", game.path)
            if title != game.title:
                game.title = title
                self.populate(self.list.currentRow())
                self.save()
            if game.temporary:
                self.scratch = tempfile.TemporaryDirectory(prefix="xxcl-guest-")
            self.run(game.arguments(self.scratch.name if self.scratch else None), game.keyboard)
        except (OSError, ValueError, subprocess.TimeoutExpired) as error:
            self.cleanup()
            QMessageBox.warning(self, "Oyun başlatılamadı", str(error))

    def run(self, args, keyboard=False):
        if self.child.state() != QProcess.ProcessState.NotRunning:
            return
        self.refresh_version()
        env = QProcessEnvironment.systemEnvironment()
        if keyboard:
            env.insert("XXCL_KEYBOARD_ONLY", "1")
        self.game_running = "--run" in args
        if self.game_running:
            game = self.games[self.list.currentRow()]
            apply_options(env, game.runtime)
            env.insert("XXCL_STATS", "1")
            self.session.begin(game.title)
            self.pages.setCurrentWidget(self.session)
            self.session.search.setFocus()
        else:
            self.pages.setEnabled(False)
        self.child.setProcessEnvironment(env)
        self.keys.setEnabled(False)
        self.add.setEnabled(False)
        self.status.setText("Çıkmak için oyun penceresini kapat.   ·   Günlük son 2.500 satırı tutar."
                            if self.game_running else "Devam etmek için açılan pencereyi kapat.")
        self.child.start(self.binary, args)

    def cleanup(self):
        if self.scratch:
            self.scratch.cleanup()
            self.scratch = None

    def process_error(self, error):
        if error == QProcess.ProcessError.FailedToStart:
            self.finished(1)

    def finished(self, code, *_):
        self.read_output()
        if self.game_running:
            self.session.finish(code)
            self.game_running = False
        self.cleanup()
        self.pages.setEnabled(True)
        self.keys.setEnabled(True)
        self.add.setEnabled(True)
        self.status.setText(f"XXCL hata kodu {code} ile kapandı. Oturum günlüğünü kontrol et."
                            if code else "Oturum kapandı.")

    def closeEvent(self, event):
        if self.child.state() != QProcess.ProcessState.NotRunning:
            event.ignore()
            QMessageBox.information(self, "XXCL", "Önce oyun veya klavye penceresini kapat.")
            return
        if self.games:
            self.update_options()
        super().closeEvent(event)


if __name__ == "__main__":
    if not any(os.environ.get(key) for key in ("DISPLAY", "WAYLAND_DISPLAY", "QT_QPA_PLATFORM")):
        sys.exit("Başlatıcı bir grafik oturumu gerektirir. Komut satırında ./xxcl dosya.xbe --run kullanın.")
    app = QApplication(sys.argv[:1])
    app.setApplicationName("XXCL")
    app.setStyle("Fusion")
    try:
        window = Launcher(sys.argv[1])
    except (OSError, TypeError, ValueError, subprocess.TimeoutExpired) as exc:
        QMessageBox.critical(None, "XXCL başlatılamadı", str(exc))
        sys.exit(1)
    window.show()
    sys.exit(app.exec())
