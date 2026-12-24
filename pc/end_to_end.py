"""Hub + virtual implement + a VT without a screen, all on this computer, on ports of their own.

    python pc/end_to_end.py <folder of the programs> <can-tcp-hub.exe> [folder for the live screens] [port]

Runs the motor test, the calibration and the test run as an operator would. Takes about a minute.
The live_*.iop files can be drawn with vt-render.
"""
import pathlib
import re
import subprocess
import sys
import tempfile
import time

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
ROOT = pathlib.Path(__file__).resolve().parents[1]
IDS = {k: int(v) for k, v in re.findall(r"(\w+) = (\d+);", (ROOT / "include/krumpli_pool_ids.hpp").read_text())}
programs, hub = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
out = pathlib.Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
folder = pathlib.Path(tempfile.mkdtemp())
PORT = int(sys.argv[4]) if len(sys.argv) > 4 else 31000   # two ports from here
results = []


def start(name, *command):
    return subprocess.Popen([str(c) for c in command], cwd=folder, stdin=subprocess.PIPE, bufsize=0,
                            stdout=subprocess.PIPE if name == "vt" else open(folder / (name + ".log"), "wb"), stderr=subprocess.STDOUT)


def tell(process, line):
    process.stdin.write((line + "\n").encode())


def answer(begin):
    while True:
        line = vt.stdout.readline()
        if not line:
            raise SystemExit("the VT stopped")
        text = line.decode("iso-8859-2").strip()
        if text.startswith(begin):
            return text


def key(name):
    tell(vt, f"key {IDS[name + '_CODE']}")


def wait(ms):
    tell(vt, f"wait {ms}")


def get(name):
    tell(vt, f"get {IDS[name]}")
    return answer(f"{IDS[name]} =").split("=", 1)[1].strip()


def number(name):
    return int(float(get(name)))


def mask():
    tell(vt, "mask")
    return int(answer("mask").split()[1])


def dump(name):
    if out:
        out.mkdir(parents=True, exist_ok=True)
        tell(vt, f"dump {out / ('live_' + name + '.iop')}")
        answer("saved")


def cups():
    """The cups that really passed, from the simulated machine."""
    mask()   # the VT has done everything asked before
    log = folder / "ecu.log"
    size = log.stat().st_size
    tell(ecu, "a")
    for _ in range(100):
        found = re.search(rb"Cs\xc3\xa9sz\xc3\xa9k: ([\d.]+)", log.read_bytes()[size:])
        if found:
            return float(found[1])
        time.sleep(0.02)
    raise SystemExit("no status from the implement")


def settles(name, value, limit_ms=3000):
    """How long until the VT shows the value, None if it never does. The implement refreshes the screen in small parts."""
    for ms in range(0, limit_ms, 100):
        if number(name) == value:
            return ms
        wait(100)
    return None


def check(what, ok, seen=""):
    print("OK    " if ok else "FAILED", what, seen, flush=True)
    results.append(bool(ok))


processes = [start("hub", hub, "--listen", f"127.0.0.1:{PORT}", "--ports", "2", "--web", "0", "--no-browser", "--no-isoaglib",
                   "--stats", "0", "--settings", folder / "hub.ini")]
try:
    time.sleep(1)
    vt = start("vt", programs / "HeadlessVT", f"127.0.0.1:{PORT}")
    ecu = start("ecu", programs / "Krumpliulteto", "--interface", f"127.0.0.1:{PORT + 1}")
    processes += [vt, ecu]
    wait(9000)
    check("pool accepted", "ok" in answer("pool parsed"))
    check("main screen", mask() == IDS["DM_MAIN"])

    key("KEY_SETTINGS")
    key("KEY_SERVICE")
    key("KEY_MOTOR_TEST")
    for _ in range(10):
        key("KEY_MOTOR_PWM_UP")
    check("PWM +", number("IN_MOTOR_TEST_PWM") == 300)
    tell(vt, f"hold {IDS['KEY_MOTOR_RUN_CODE']} 1500")
    wait(700)
    pulses = number("OUT_MOTOR_TEST_PULSES")
    check("the motor turns while held", pulses > 50, f"{pulses} pulses")
    wait(800)
    after, hz = number("OUT_MOTOR_TEST_PULSES"), number("OUT_MOTOR_TEST_HZ")
    check("and stops on release", after == pulses and hz == 0, f"{after} pulses, {hz} pulses/s")
    key("KEY_HOME")

    key("KEY_CALIBRATE")
    tell(vt, f"set {IDS['IN_CAL_CUPS']} 10")
    tell(vt, f"hold {IDS['KEY_CAL_JOG_CODE']} 600")
    wait(800)
    check("jog", number("OUT_CAL_PULSES") > 0, f"{get('OUT_CAL_PULSES')} pulses")
    key("KEY_CAL_ZERO")
    zero = cups()
    key("KEY_CAL_START_STOP")
    wait(1000)
    dump("calibration")
    wait(6500)
    turned = cups() - zero
    check("stops by itself just before cup N", 9.2 < turned < 10.0, f"{turned:.2f} cups, {get('OUT_CAL_MESSAGE')}")
    for _ in range(12):
        if cups() - zero >= 9.97:
            break
        key("KEY_CAL_JOG_FINE")
        wait(300)
    wait(1000)   # the motor has to run out
    new = number("OUT_CAL_NEW")
    check("new value", new == number("OUT_CAL_PULSES") * 10 and abs(new / 13040 - 1) < 0.02, f"{new / 100} (machine: 130.4)")
    key("KEY_CAL_SAVE")
    times = settles("IN_PULSES_PER_CUP", new), settles("OUT_CAL_OLD", new)
    check("saved", None not in times, f"{get('OUT_CAL_MESSAGE')}, shown after {times} ms, {number('IN_PULSES_PER_CUP')} {number('OUT_CAL_OLD')}")
    key("KEY_HOME")

    key("KEY_TEST_RUN")
    check("test run screen", mask() == IDS["DM_TEST_RUN"] and number("IN_TEST_SPACING") == number("IN_TARGET_SPACING"))
    key("KEY_CAL_START_STOP")
    wait(7000)
    target, actual = number("OUT_TEST_CUPS_TARGET"), number("OUT_TEST_CUPS_ACTUAL")
    check("follows the target", target == 556 and abs(actual - target) <= 12, f"{actual / 100} of {target / 100} cup/s")
    check("position error", abs(number("OUT_TEST_POSITION_ERROR") - 10000) <= 10, get("OUT_TEST_MESSAGE"))
    check("maximum speed estimate", 60 < number("OUT_TEST_MAX_SPEED") < 200, f"{number('OUT_TEST_MAX_SPEED') / 10} km/h")
    dump("test_run")
    tell(ecu, "m")
    wait(1200)
    stopped = cups()
    wait(500)
    late, shown = cups() - stopped, settles("OUT_TEST_CUPS_ACTUAL", 0)
    check("lowering the planter stops it", late < 0.02 and shown is not None,
          f"{get('OUT_TEST_MESSAGE')}, {late:.3f} cups after 1.2 s, 0 shown {shown} ms later")
    key("KEY_CAL_START_STOP")
    wait(700)
    check("does not start lowered", number("OUT_TEST_CUPS_ACTUAL") == 0, get("OUT_TEST_MESSAGE"))
    tell(ecu, "m")
    wait(500)
    key("KEY_CAL_START_STOP")
    wait(2000)
    check("runs again when lifted", number("OUT_TEST_CUPS_ACTUAL") > 300)
    tell(ecu, "e")
    wait(2500)
    check("jam alarm", mask() == IDS["AM_JAM"])
    dump("jam")
    key("KEY_ALARM_ACK")
    check("back to the test run, stopped", mask() == IDS["DM_TEST_RUN"], get("OUT_TEST_MESSAGE"))
    vt.stdin.close()
    vt.wait(10)
finally:
    for p in processes[::-1]:
        p.kill()
if not results or not all(results):
    print((folder / "ecu.log").read_text(encoding="utf-8", errors="replace")[-2500:])
    sys.exit(1)
