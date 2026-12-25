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


with tempfile.TemporaryDirectory(prefix="xxcl-launcher-") as directory:
    root = Path(directory)
    capture = root / "output.bmp"
    os.environ.update(XDG_DATA_HOME=directory, XDG_CONFIG_HOME=directory,
                      XXCL_CAPTURE_FRAME=str(capture), SDL_VIDEODRIVER="dummy",
                      QT_QPA_PLATFORM="offscreen")
    for key in ("XXCL_CAPTURE_INTERVAL", "XXCL_CAPTURE_DRAW", "XXCL_CAPTURE_FLIP"):
        os.environ.pop(key, None)
    app = QApplication([])
    first = root / "Gece nöbeti & test.xbe"
    second = root / "other.XBE"
    make_xbe(first)
    make_xbe(second)
    window = Launcher(binary)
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
        deadline = time.monotonic() + 5
        while not capture.exists() and time.monotonic() < deadline:
            app.processEvents()
            time.sleep(.01)
        assert capture.exists(), "generated XBE did not present a frame"
    finally:
        process.terminate()
        process.waitForFinished(2000)
    assert not scratch.exists() and window.pages.isEnabled()
    window.remove.click()
    assert first.is_file() and window.games[0].path == str(second)
    assert not window.keyboard.isChecked() and window.hdd.isEnabled()
    assert window.renderer.currentData() == "auto"
    window.close()
