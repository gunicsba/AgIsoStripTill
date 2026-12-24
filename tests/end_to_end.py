"""Hub + simulated tractor + strip-till ECU + a VT without a screen, all on this computer.

    python tests/end_to_end.py <build folder> <proemion_hub.py> <output folder> [hu|en] [first port]

Checks the whole chain and saves the screens as they look with live values (live_*.iop), to draw with vt-render.
"""

import pathlib
import re
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
IDS = {k: int(v) for k, v in re.findall(r"(\w+) = (\d+);", (ROOT / "include/pool_ids.hpp").read_text())}
build, hub, out = (pathlib.Path(a).resolve() for a in sys.argv[1:4])
lang = sys.argv[4] if len(sys.argv) > 4 else "hu"
port = int(sys.argv[5]) if len(sys.argv) > 5 else 30000  # another one leaves a running hub alone
out.mkdir(parents=True, exist_ok=True)
folder = tempfile.mkdtemp()


def start(name, *command):
    return subprocess.Popen([str(c) for c in command], cwd=folder, stdin=subprocess.PIPE, bufsize=0,
                            stdout=subprocess.PIPE if name == "vt" else open(f"{folder}/{name}.log", "wb"), stderr=subprocess.STDOUT)


def tell(process, line):
    process.stdin.write((line + "\n").encode())


def answer(start_text):
    while True:
        line = vt.stdout.readline()
        if not line:
            raise SystemExit("the VT stopped")
        text = line.decode("latin-1").strip()
        if text.startswith(start_text):
            return text


def key(name):
    tell(vt, f"key {IDS[name + '_CODE']}")


def button(name, repeats=0):
    tell(vt, f"button {IDS[name]} {IDS[name + '_CODE']} {repeats}")


def wait(ms):
    tell(vt, f"wait {ms}")


def put(name, value):
    tell(vt, f"set {IDS[name]} {value}")


def get(name):
    tell(vt, f"get {IDS[name]}")
    return answer(f"{IDS[name]} =").split("=", 1)[1].strip()


def mask():
    tell(vt, "mask")
    return int(answer("mask").split()[1])


def dump(name):
    tell(vt, f"dump {out / ('live_' + name + '.iop')}")
    answer("saved")


def check(what, ok, seen=""):
    print("OK    " if ok else "FAILED", what, seen)
    results.append(ok)


results = []
processes = [start("hub", sys.executable, hub, "--listen", f"127.0.0.1:{port}", "--stats", "0", "--no-isoaglib")]
try:
    time.sleep(1)
    ecu = start("ecu", build / "StripTill", "--lang", lang, "--interface", f"127.0.0.1:{port + 2}")
    tractor = start("tractor", build / "StripTill", "--tractor", "--interface", f"127.0.0.1:{port + 3}")
    vt = start("vt", build / "HeadlessVT", f"127.0.0.1:{port}")
    processes += [ecu, tractor, vt]
    wait(9000)
    check("pool accepted", "ok" in answer("pool parsed"))
    check("main screen", mask() == IDS["DM_MAIN"])
    check("off after power-up", get("OUT_DUTY1") == "100")
    wait(1500)
    dump("off")
    key("KEY_ONOFF")
    wait(9000)
    for i, target in ((1, 600), (2, 600), (3, 40)):
        actual = int(get(f"OUT_ACTUAL{i}"))
        check(f"circuit {i} reaches its target", abs(actual - target) <= 15, f"{actual / 10} bar of {target / 10}")
    button("BTN_PLUS1", 4)
    button("BTN_MINUS2")
    button("BTN_PLUS3")
    wait(6000)
    for i, target in ((1, 650), (2, 590), (3, 41)):
        check(f"circuit {i}: the buttons change the target", get(f"IN_TARGET{i}") == str(target), get(f"IN_TARGET{i}"))
        check(f"circuit {i} follows it", abs(int(get(f"OUT_ACTUAL{i}")) - target) <= 15, get(f"OUT_ACTUAL{i}"))
    check("speed from the bus", abs(int(get("OUT_SPEED")) - 80) <= 1)
    check("PTO from the bus", get("OUT_PTO") == "540")
    revs = int(get("OUT_REVS")) / 100
    check("revs per m2", abs(revs - 540 / (8 / 0.06 * 4.5)) < 0.02, str(revs))
    check("working", get("STR_WORK") in ("IGEN", "YES"))
    dump("main")
    key("KEY_CAL")
    for _ in range(3):
        key("KEY_NEXT")
    put("IN_CAL_LOW_EN", 1)
    put("IN_CAL_LOW", 1000)
    wait(800)
    dump("cal")
    key("KEY_HOME")
    check("no alarm while the supply is good", mask() == IDS["DM_MAIN"])
    tell(ecu, "supply 50")
    wait(3500)
    check("alarm when the supply is low", mask() == IDS["AM_FAULT"], get("STR_ALARM1") + " | " + get("STR_ALARM2"))
    dump("alarm")
    key("KEY_ACK")
    check("back after the acknowledge", mask() == IDS["DM_MAIN"])
    wait(800)
    dump("fault")
    tell(ecu, "supply 180")
    key("KEY_ONOFF")
    tell(tractor, "signal 0")
    wait(2500)
    check("no speed alarm while the control is off", mask() == IDS["DM_MAIN"])
    key("KEY_ONOFF")
    wait(500)
    check("alarm when the speed signal is missing", mask() == IDS["AM_SPEED"], str(mask()))
    dump("speed")
    key("KEY_ACK")
    wait(2000)
    check("back after the acknowledge, the control is still on", mask() == IDS["DM_MAIN"] and get("STR_STATUS") in ("BE", "ON"), get("STR_STATUS"))
    tell(tractor, "signal 1")
    wait(1000)
    check("no alarm with the signal", mask() == IDS["DM_MAIN"])  # its answer also makes the tractor wait
    tell(tractor, "signal 0")
    wait(2500)
    check("a new loss is a new alarm", mask() == IDS["AM_SPEED"], str(mask()))
    tell(tractor, "signal 1")
    wait(1000)
    check("the alarm goes away when the signal is back", mask() == IDS["DM_MAIN"], str(mask()))
    key("KEY_ONOFF")
    tell(vt, "stop 1")
    key("KEY_ONOFF")
    check("the stop button is shown, and the control does not start", get("STR_STATUS") == "STOP")
    tell(vt, "stop 0")
    wait(1500)
    check("it does not start by itself when the button is released", get("STR_STATUS") in ("KI", "OFF"), get("STR_STATUS"))
    key("KEY_ONOFF")
    wait(1000)
    check("the key starts it again", get("STR_STATUS") in ("BE", "ON"), get("STR_STATUS"))
    tell(vt, "stop 1")
    check("the stop button stops it", get("STR_STATUS") == "STOP" and get("OUT_DUTY1") == "100", get("STR_STATUS"))
    tell(vt, "stop 0")
    wait(1000)
    key("KEY_OUT")
    key("KEY_NEXT")
    key("KEY_NEXT")
    wait(500)
    dump("out")
    key("KEY_HOME")
    key("KEY_BUS")
    wait(1200)
    dump("bus")
    key("KEY_HOME")
    key("KEY_TEST")
    key("KEY_TEST_ONOFF")
    check("no output test while driving", get("STR_TEST") in ("KI", "OFF"))
    tell(tractor, "speed 0")
    tell(ecu, "din 0 1")
    tell(ecu, "flow 0 42.5")
    wait(1500)
    key("KEY_TEST_ONOFF")
    put("IN_TEST1", 150)
    put("IN_TEST10", 40)
    wait(800)
    check("output test at standstill", get("STR_TEST") in ("TESZT", "TEST"))
    dump("test")
    tell(tractor, "speed 5")
    wait(1000)
    seen = get("STR_TEST")
    check("the output test ends when the machine moves", seen in ("KI", "OFF"), seen)
    tell(tractor, "speed 0")
    wait(1000)
    key("KEY_TEST_ONOFF")
    put("IN_TEST1", 150)
    check("the output test starts again", get("STR_TEST") in ("TESZT", "TEST"))
    tell(vt, "stop 1")
    check("the stop button ends it", get("STR_TEST") == "STOP" and get("IN_TEST1") == "100", get("IN_TEST1"))
    tell(vt, "stop 0")
    wait(1000)
    check("and it stays off", get("STR_TEST") in ("KI", "OFF"))
    key("KEY_HOME")
    key("KEY_GEO")
    put("IN_ROWS", 8)
    wait(800)
    check("width follows the rows", get("OUT_WIDTH") == "6000")
    dump("geo")
    key("KEY_HOME")
    wait(1500)
    check("the terminal stays connected after the change", mask() == IDS["DM_MAIN"])
    vt.stdin.close()
    vt.wait(10)
finally:
    for p in processes[::-1]:
        p.kill()
log = pathlib.Path(folder, "ecu.log").read_text(errors="replace")
print("stack errors:", len(re.findall(r"\[(Error|Critical)", re.sub(r"\x1b\[[0-9;]*m", "", log))))
if not all(results):
    print(log[-3000:])
sys.exit(0 if all(results) else 1)
