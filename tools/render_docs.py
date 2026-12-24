"""Draws the pictures of the manuals from the screens that tests/end_to_end.py saved.

    python tests/end_to_end.py <build folder> <proemion_hub.py> out hu
    python tools/render_docs.py <vt-render> out docs/hu
"""

import pathlib
import shutil
import subprocess
import sys
import tempfile

SCREENS = {"main": 1000, "cal": 1001, "out": 1002, "test": 1003, "bus": 1004, "geo": 1005, "alarm": 1100, "speed": 1101, "off": 1000, "fault": 1000}

renderer, live, docs = sys.argv[1], *(pathlib.Path(a) for a in sys.argv[2:4])
for name, mask in SCREENS.items():
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run([renderer, "--pool", str(live / f"live_{name}.iop"), "--out", folder], check=True, stdout=subprocess.DEVNULL)
        target = f"main_{name}.png" if name in ("off", "fault") else f"screen_{mask}.png"
        shutil.copy(pathlib.Path(folder, f"screen_{mask}.png"), docs / target)
