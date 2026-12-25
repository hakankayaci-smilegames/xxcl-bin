"""Exercise the installed launcher and a generated XBE without a desktop or a game."""
import os
from pathlib import Path
import sys
import tempfile
import time

from first_frame import make_xbe

binary = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(binary.parent))
from launcher import Launcher, QApplication, query
from runtime_panel import Advanced, apply_options, valid_options
from PyQt6.QtCore import QProcessEnvironment, QTimer


with tempfile.TemporaryDirectory(prefix="xxcl-launcher-") as directory:
    root = Path(directory)
    capture = root / "output.bmp"
    os.environ.update(XDG_DATA_HOME=directory, XDG_CONFIG_HOME=directory,
                      XXCL_CAPTURE_FRAME=str(capture), SDL_VIDEODRIVER="dummy",
                      QT_QPA_PLATFORM="offscreen", SDL_AUDIODRIVER="dummy")
    for key in ("XXCL_CAPTURE_INTERVAL", "XXCL_CAPTURE_DRAW", "XXCL_CAPTURE_FLIP"):
        os.environ.pop(key, None)
    app = QApplication([])
    first = root / "Gece nöbeti & test.xbe"
    second = root / "other.XBE"
    make_xbe(first)
    make_xbe(second)
    window = Launcher(binary)
    assert not valid_options({"AUDIO_BUFFER_MS": "-1"})
    assert not valid_options({"AUDIO_VOLUME": "101"})
    assert not valid_options({"OTHER": "1"})
    muted = Advanced(window, {"VP_AUDIO": "0", "AUDIO_VOLUME": "0"})
    assert not muted.volume.isEnabled() and not muted.buffer.isEnabled()
    env = QProcessEnvironment()
    env.insert("XXCL_TRACE_USB", "1")
    apply_options(env, muted.options())
    assert not env.contains("XXCL_TRACE_USB") and env.value("XXCL_VP_AUDIO") == "0"
    muted.load({})
    assert muted.volume.isEnabled() and muted.volume.value() == 80
    muted.deleteLater()
    window.show()
    app.processEvents()
    assert window.pages.currentIndex() == 0
    window.add_files([first, second, first])
    assert len(window.games) == 2 and window.list.currentRow() == 0
    assert window.games[0].title == "Night Watch"
    assert window.games[0].default_hdd != window.games[1].default_hdd
    assert query(binary, first, "--check-imports") == "0 missing of 0 imports"
    assert query(binary, "--version") == "XXCL " + window.version.text()[1:]
    window.keyboard.click()
    window.temporary.click()
    assert window.renderer.currentData() == "auto"
    window.renderer.setCurrentIndex(window.renderer.findData("software"))

    def tune():
        dialog = app.activeModalWidget()
        dialog.volume.setValue(46)
        dialog.buffer.setCurrentIndex(dialog.buffer.findData("96"))
        dialog.traces["TRACE_USB"].setChecked(True)
        dialog.accept()

    QTimer.singleShot(0, tune)
    window.advanced.click()
    assert window.games[0].runtime["AUDIO_VOLUME"] == "46"
    assert not window.games[1].runtime
    window.close()

    window = Launcher(binary)
    window.show()
    app.processEvents()
    assert window.keyboard.isChecked() and not window.hdd.isEnabled()
    assert window.renderer.currentData() == "software"
    window.start.click()
    process = window.child
    try:
        assert process.waitForStarted(3000)
        args = process.arguments()
        assert args[args.index("--renderer") + 1] == "software"
        scratch = Path(args[args.index("--hdd-root") + 1])
        assert scratch.is_dir() and process.arguments()[2:4] == ["--dvd-root", directory]
        assert process.processEnvironment().value("XXCL_KEYBOARD_ONLY") == "1"
        env = process.processEnvironment()
        assert env.value("XXCL_AUDIO_BUFFER_MS") == "96" and env.value("XXCL_AUDIO_VOLUME") == "46"
        assert env.value("XXCL_TRACE_USB") == "1" and env.value("XXCL_STATS") == "1"
        assert window.pages.currentWidget() == window.session
        deadline = time.monotonic() + 5
        while (not capture.exists() or not window.session.graphs["fps"].history) and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(.01)
        assert window.session.graphs["fps"].history
        assert "volume=46%" in window.session.console.toPlainText()
        assert capture.exists(), "generated XBE did not present a frame"
    finally:
        process.terminate()
        process.waitForFinished(2000)
    assert not scratch.exists() and window.pages.isEnabled()
    assert window.session.back.isEnabled() and window.session.console.toPlainText()
    window.session.back.click()
    assert window.pages.currentIndex() == 1
    session = window.session
    session.begin("Test")
    assert not session.graphs["fps"].history and not session.console.toPlainText()
    text = "[USB] giriş".encode()
    session.feed(text[:-1])
    session.feed(text[-1:] + b"\n[STATS] fps=29.5 draws=120 buffer=42 peak=16384 ")
    session.feed(b"underruns=2 drops=4 rate=48000\n")
    session.flush()
    assert session.graphs["peak"].history[-1] == 50 and session.graphs["fps"].history[-1] == 29.5
    assert "giriş" in session.console.toPlainText()
    session.freeze.click()
    session.feed(b"[APU] test\n")
    session.flush()
    assert "[APU]" not in session.console.toPlainText()
    session.freeze.click()
    session.search.setText("apu")
    assert session.console.toPlainText() == "[APU] test"
    session.search.clear()
    session.feed(b"row\n" * 1000)
    session.flush()
    session.feed(b"end")
    session.finish(0)
    assert "500 satır atlandı" in session.console.toPlainText()
    assert session.console.toPlainText().endswith("end")
    window.remove.click()
    assert first.is_file() and window.games[0].path == str(second)
    assert not window.keyboard.isChecked() and window.hdd.isEnabled()
    assert window.renderer.currentData() == "auto"
    window.close()
