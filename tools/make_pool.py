"""Builds the potato planter VT object pool and the C++ header with its object ids.

    python tools/make_pool.py

Writes:
    pool/krumpliulteto.iop          the object pool (ISO 11783-6, VT version 4)
    include/krumpli_pool_ids.hpp    object ids and key codes for the ECU firmware

Layout: data masks are 480 x 480, soft keys 60 x 60 (the AgIsoVirtualTerminal defaults).
Texts are Hungarian, ISO 8859-2 (font type 2). Python 3.10+, standard library only.
"""

import hashlib
import pathlib
import struct

ROOT = pathlib.Path(__file__).resolve().parents[1]

# --- Colours ---------------------------------------------------------------------------------
BLACK, WHITE, GREEN, TEAL, MAROON, PURPLE, OLIVE, SILVER = range(8)
GREY, BLUE, LIME, CYAN, RED, MAGENTA, YELLOW, NAVY = range(8, 16)


def rgb(r, g, b):
    """Colour of the 6x6x6 cube in the standard palette, each component 0..5 (0x00, 0x33 .. 0xFF)."""
    return 16 + r * 36 + g * 6 + b


DARK_GREEN = rgb(0, 2, 0)
POTATO = rgb(4, 3, 1)
POTATO_DARK = rgb(3, 2, 0)
PANEL = rgb(5, 5, 5)
BACKGROUND = rgb(4, 4, 4)
LABEL = rgb(1, 1, 1)
ALARM_RED = rgb(4, 0, 0)
KEY_BG = rgb(4, 4, 3)

# --- Font sizes ------------------------------------------------------------------------------
F6x8, F8x8, F8x12, F12x16, F16x16, F16x24, F24x32, F32x32, F32x48, F48x64 = range(10)
LATIN2 = 2  # ISO 8859-2, Hungarian ő and ű

# --- Justification (VT 4): horizontal | vertical ---------------------------------------------
LEFT, CENTER, RIGHT = 0, 1, 2
TOP, MIDDLE, BOTTOM = 0, 4, 8

NONE = 0xFFFF


def u8(v):
    return struct.pack("<B", v)


def u16(v):
    return struct.pack("<H", v)


def i16(v):
    return struct.pack("<h", v)


def u32(v):
    return struct.pack("<I", v)


def i32(v):
    return struct.pack("<i", v)


def f32(v):
    return struct.pack("<f", v)


def children(items):
    """List of (object id, x, y)."""
    return b"".join(u16(i) + i16(x) + i16(y) for i, x, y in items)


class Pool:
    def __init__(self):
        self.objects = {}
        self.order = []
        self.references = []
        self.names = {}
        self.fonts = {}
        self.lines = {}
        self.fills = {}
        self.next_auto = 30000

    def add(self, object_id, body, refs=(), name=None):
        if object_id in self.objects:
            raise ValueError(f"duplicate object id {object_id}")
        self.objects[object_id] = u16(object_id) + body
        self.order.append(object_id)
        self.references += [(object_id, r) for r in refs if r != NONE]
        if name:
            self.names[name] = object_id
        return object_id

    def auto(self):
        self.next_auto += 1
        return self.next_auto

    # Attributes are shared: one object per distinct look.
    def font(self, colour, size, style=0):
        key = (colour, size, style)
        if key not in self.fonts:
            self.fonts[key] = self.add(self.auto(), u8(23) + u8(colour) + u8(size) + u8(LATIN2) + u8(style) + u8(0))
        return self.fonts[key]

    def line(self, colour, width=1, art=0xFFFF):
        key = (colour, width, art)
        if key not in self.lines:
            self.lines[key] = self.add(self.auto(), u8(24) + u8(colour) + u8(width) + u16(art) + u8(0))
        return self.lines[key]

    def fill(self, colour):
        if colour not in self.fills:
            self.fills[colour] = self.add(self.auto(), u8(25) + u8(2) + u8(colour) + u16(NONE) + u8(0))
        return self.fills[colour]

    # Output objects ----------------------------------------------------------------------
    def text(self, w, h, text, colour=BLACK, size=F8x12, just=LEFT | MIDDLE, bg=WHITE, transparent=True, object_id=None, name=None, wrap=False,
             length=0):
        # Change String Value cannot make a string longer than it is in the pool: pad to the longest runtime text
        text = text.center(length) if just & 3 == CENTER else text.ljust(length)
        data = text.encode("iso-8859-2")
        font = self.font(colour, size)
        return self.add(object_id or self.auto(),
                        u8(11) + u16(w) + u16(h) + u8(bg) + u16(font) + u8((1 if transparent else 0) | (2 if wrap else 0)) + u16(NONE) +
                        u8(just) + u16(len(data)) + data + u8(0), refs=[font], name=name)

    def number(self, object_id, w, h, value, scale, decimals, colour=BLACK, size=F16x24, just=RIGHT | MIDDLE, offset=0, name=None,
               var=NONE):
        font = self.font(colour, size)
        return self.add(object_id, u8(12) + u16(w) + u16(h) + u8(WHITE) + u16(font) + u8(1) + u16(var) + u32(value) +
                        i32(offset) + f32(scale) + u8(decimals) + u8(0) + u8(just) + u8(0), refs=[font, var], name=name)

    def number_variable(self, object_id, value, name=None):
        return self.add(object_id, u8(21) + u32(value), name=name)

    def input_number(self, object_id, w, h, value, minimum, maximum, scale, decimals, size=F16x24, name=None):
        font = self.font(BLACK, size)
        return self.add(object_id, u8(9) + u16(w) + u16(h) + u8(WHITE) + u16(font) + u8(0) + u16(NONE) + u32(value) +
                        u32(minimum) + u32(maximum) + i32(0) + f32(scale) + u8(decimals) + u8(0) + u8(RIGHT | MIDDLE) +
                        u8(1) + u8(0), refs=[font], name=name)

    def input_list(self, object_id, w, h, value, items, name=None):
        """Input list of fixed texts; the value is the index of the selected item."""
        return self.add(object_id, u8(10) + u16(w) + u16(h) + u16(NONE) + u8(value) + u8(len(items)) + u8(1) + u8(0) +
                        b"".join(u16(i) for i in items), refs=list(items), name=name)

    def rect(self, w, h, fill_colour, line_colour=None, line_width=1, object_id=None, name=None):
        line = self.line(line_colour if line_colour is not None else fill_colour, line_width)
        fill = self.fill(fill_colour)
        return self.add(object_id or self.auto(), u8(14) + u16(line) + u16(w) + u16(h) + u8(0) + u16(fill) + u8(0),
                        refs=[line, fill], name=name)

    def hline(self, w, colour, width=1):
        line = self.line(colour, width)
        return self.add(self.auto(), u8(13) + u16(line) + u16(w) + u16(1) + u8(0) + u8(0), refs=[line])

    def ellipse(self, w, h, fill_colour, line_colour, line_width=1, object_id=None, name=None):
        line = self.line(line_colour, line_width)
        fill = self.fill(fill_colour)
        return self.add(object_id or self.auto(), u8(15) + u16(line) + u16(w) + u16(h) + u8(0) + u8(0) + u8(0) + u16(fill) + u8(0),
                        refs=[line, fill], name=name)

    def polygon(self, w, h, points, fill_colour, line_colour, line_width=1):
        line = self.line(line_colour, line_width)
        fill = self.fill(fill_colour)
        body = (u8(16) + u16(w) + u16(h) + u16(line) + u16(fill) + u8(0) + u8(len(points)) + u8(0) +
                b"".join(u16(x) + u16(y) for x, y in points))
        return self.add(self.auto(), body, refs=[line, fill])

    def bar(self, object_id, w, h, value, colour, ticks=0, target=None, name=None, maximum=100, var=NONE):
        options = 0x01 | 0x10 | 0x20  # border, horizontal, grows to the right
        if target is not None:
            options |= 0x02
        if ticks:
            options |= 0x04
        return self.add(object_id, u8(18) + u16(w) + u16(h) + u8(colour) + u8(BLACK) + u8(options) + u8(ticks) +
                        u16(0) + u16(maximum) + u16(var) + u16(value) + u16(NONE) + u16(target or 0) + u8(0),
                        refs=[var], name=name)

    def container(self, w, h, items):
        return self.add(self.auto(), u8(3) + u16(w) + u16(h) + u8(0) + u8(len(items)) + u8(0) + children(items),
                        refs=[i for i, _, _ in items])

    # Masks -------------------------------------------------------------------------------
    def data_mask(self, object_id, soft_key_mask, items, bg=BACKGROUND, name=None):
        return self.add(object_id, u8(1) + u8(bg) + u16(soft_key_mask) + u8(len(items)) + u8(0) + children(items),
                        refs=[soft_key_mask] + [i for i, _, _ in items], name=name)

    def alarm_mask(self, object_id, soft_key_mask, items, priority=0, acoustic=0, bg=ALARM_RED, name=None):
        return self.add(object_id, u8(2) + u8(bg) + u16(soft_key_mask) + u8(priority) + u8(acoustic) + u8(len(items)) + u8(0) +
                        children(items), refs=[soft_key_mask] + [i for i, _, _ in items], name=name)

    def soft_key_mask(self, object_id, keys, name=None):
        return self.add(object_id, u8(4) + u8(BACKGROUND) + u8(len(keys)) + u8(0) + b"".join(u16(k) for k in keys),
                        refs=keys, name=name)

    def key(self, object_id, key_code, items, bg=KEY_BG, name=None):
        return self.add(object_id, u8(5) + u8(bg) + u8(key_code) + u8(len(items)) + u8(0) + children(items),
                        refs=[i for i, _, _ in items], name=name)

    def working_set(self, active_mask, items):
        body = (u8(0) + u8(PANEL) + u8(1) + u16(active_mask) + u8(len(items)) + u8(0) + u8(1) + children(items) + b"hu")
        self.add(0, body, refs=[active_mask] + [i for i, _, _ in items])
        self.order.remove(0)
        self.order.insert(0, 0)  # the working set goes first

    def build(self):
        missing = sorted({r for _, r in self.references if r not in self.objects})
        if missing:
            raise ValueError(f"referenced objects missing: {missing}")
        return b"".join(self.objects[i] for i in self.order)


# --- Object ids -----------------------------------------------------------------------------
# Masks
DM_MAIN, DM_SETTINGS, DM_SERVICE, DM_CALIBRATION, DM_TEST_RUN, DM_MOTOR_TEST = 1000, 1001, 1002, 1003, 1004, 1005
AM_JAM, AM_LAG, AM_NO_SPEED, AM_MOTOR = 1100, 1101, 1102, 1103
SKM_MAIN, SKM_SETTINGS, SKM_SERVICE, SKM_CALIBRATION, SKM_TEST_RUN, SKM_MOTOR_TEST = 2000, 2001, 2002, 2003, 2004, 2005
SKM_ALARM = 2100

# Keys and their key codes (the code the ECU gets in the Soft Key Activation message)
KEYS = {
    "KEY_SPACING_UP": (5000, 1),
    "KEY_SPACING_DOWN": (5001, 2),
    "KEY_RESET_COUNTERS": (5003, 4),
    "KEY_SETTINGS": (5004, 5),
    "KEY_SERVICE": (5005, 6),
    "KEY_HOME": (5006, 7),
    "KEY_CALIBRATE": (5007, 8),
    "KEY_ALARM_ACK": (5008, 9),
    # Calibration screen. JOG runs the motor slowly while held (pressed/held/released), JOG_FINE moves one small step
    "KEY_CAL_JOG": (5009, 10),
    "KEY_CAL_JOG_FINE": (5010, 11),
    "KEY_CAL_ZERO": (5011, 12),
    "KEY_CAL_START_STOP": (5012, 13),
    "KEY_CAL_SAVE": (5013, 14),
    # Test run screen (START/STOP is KEY_CAL_START_STOP, the active mask tells which screen it belongs to)
    "KEY_TEST_RUN": (5014, 15),
    "KEY_TEST_SPEED_UP": (5015, 16),
    "KEY_TEST_SPEED_DOWN": (5016, 17),
    # Motor test screen. RUN turns the motor at the set PWM only while held (pressed/held/released)
    "KEY_MOTOR_TEST": (5017, 18),
    "KEY_MOTOR_PWM_UP": (5018, 19),
    "KEY_MOTOR_PWM_DOWN": (5019, 20),
    "KEY_MOTOR_RUN": (5020, 21),
}

# Values the ECU changes at runtime (Change Numeric Value / Change String Value / Change Attribute)
IN_TARGET_SPACING = 6000          # mm, shown as cm with 1 decimal
OUT_ACTUAL_SPACING = 6001         # mm
OUT_SEEDS_PER_HA = 6002           # tő/ha
OUT_SPEED = 6003                  # 0.01 km/h
OUT_SPEED_SOURCE = 6004           # string, 6 chars: "MSS", "GROUND", "WHEEL", "NINCS"
OUT_WORK_SWITCH_TEXT = 6005       # string, 5 chars: "LENT" / "FENT"
OBJ_WORK_SWITCH_LED = 6006        # ellipse, change its fill attribute
OUT_STATUS_TEXT = 6007            # string, 9 chars: "DOLGOZIK" / "ÁLL" / "RIASZTÁS"
OBJ_STATUS_BOX = 6008             # rectangle, change its fill attribute
OUT_MOTOR_PWM_BAR = 6009          # shows VAR_MOTOR_PWM
OUT_MOTOR_PWM = 6010              # shows VAR_MOTOR_PWM
OUT_POSITION_ERROR_BAR = 6011     # 0..100, 50 = no error
OUT_POSITION_ERROR = 6012         # 0.01 cup, offset so that 0 cup = 10000
OUT_AREA_DAY = 6013               # 0.01 ha
OUT_AREA_TOTAL = 6014             # 0.1 ha
OUT_SEEDS_DAY = 6015              # pieces
OUT_SEEDS_TOTAL = 6016            # pieces
OUT_MOTOR_STATE = 6017            # string, 8 chars
OUT_MOTOR_CURRENT = 6018          # 0.1 A
VAR_MOTOR_PWM = 6019              # number variable, 0.01 % (0..10000): PWM bar and number together
OUT_MOTOR_RPM = 6020              # 1/min

# Settings
IN_ROW_SPACING = 6100             # cm
IN_ROW_COUNT = 6101
IN_SPACING_STEP = 6102            # mm, shown as cm
IN_START_ADVANCE = 6103           # mm, shown as cm
IN_SPEED_DEADBAND = 6104          # 0.1 km/h
IN_PULSES_PER_CUP = 6105         # 0.01 pulse, measured by the calibration (or typed in)
IN_WORK_SWITCH_INVERT = 6106      # input list: 0 = NORMÁL (contact closed = lowered), 1 = FORDÍTOTT

# Service
IN_KP_POS = 6200                  # 0.01
IN_PI_KP = 6201                   # 0.01
IN_PI_KI = 6202                   # 0.01
IN_MAX_LAG = 6203                 # 0.1 cup
IN_CURRENT_LIMIT = 6204           # 0.1 A
IN_SOFT_START = 6205              # ms

# Calibration (DM_CALIBRATION)
IN_CAL_CUPS = 6300                # N, cups to turn, 10..100
OUT_CAL_PULSES = 6301             # pulses counted since ZERO
OUT_CAL_CUPS_DONE = 6302          # 0.1 cup, estimate from the old pulses per cup (0 if there is none)
OUT_CAL_NEW = 6303                # 0.01 pulse per cup, pulses / N
OUT_CAL_OLD = 6304                # 0.01 pulse per cup, the value in use
OUT_CAL_DEVIATION = 6305          # 0.01 %, offset so that 0 % = 100000
OUT_CAL_MESSAGE = 6306            # string, 40 chars: what to do next
OBJ_CAL_STEP1 = 6307              # step circles: change the fill to FILL_GREEN (done),
OBJ_CAL_STEP2 = 6308              #   FILL_ORANGE (current) or FILL_GREY (not yet)
OBJ_CAL_STEP3 = 6309

# Test run (DM_TEST_RUN): the motor runs as in the field, the distance is simulated from the target speed
IN_TEST_SPEED = 6400              # 0.1 km/h, 0.5..20.0
IN_TEST_SPACING = 6401            # mm, shown as cm; copied from IN_TARGET_SPACING when the screen opens
OUT_TEST_CUPS_TARGET = 6402       # 0.01 cup/s, speed / spacing
OUT_TEST_CUPS_ACTUAL = 6403       # 0.01 cup/s, from the encoder
OUT_TEST_RPM_TARGET = 6404        # 1/min
OUT_TEST_RPM_ACTUAL = 6405        # 1/min
OUT_TEST_PWM_BAR = 6406           # shows VAR_MOTOR_PWM
OUT_TEST_PWM = 6407               # shows VAR_MOTOR_PWM
OUT_TEST_CURRENT = 6408           # 0.1 A
OUT_TEST_POSITION_ERROR = 6409    # 0.01 cup, offset so that 0 cup = 10000
OUT_TEST_DISTANCE = 6410          # 0.1 m, simulated distance since START
OUT_TEST_MAX_SPEED = 6411         # 0.1 km/h, estimate: speed * max PWM / PWM
OUT_TEST_MESSAGE = 6412           # string, 40 chars

# Motor test (DM_MOTOR_TEST): open loop, fixed PWM while RUN is held; for finding the minimum PWM
IN_MOTOR_TEST_PWM = 6500          # 0.1 %, 0..100.0; PWM +/- change it by 1 %
OUT_MOTOR_TEST_STATE = 6501       # string, 8 chars: "ÁLL" / "FOROG"
OBJ_MOTOR_TEST_LED = 6502         # ellipse, change its fill: FILL_GREEN (turning) / FILL_GREY (stopped)
OUT_MOTOR_TEST_PWM_BAR = 6503     # shows VAR_MOTOR_PWM (the PWM actually output, 0 when stopped)
OUT_MOTOR_TEST_PWM = 6504         # shows VAR_MOTOR_PWM
OUT_MOTOR_TEST_HZ = 6505          # encoder pulses per second
OUT_MOTOR_TEST_CUPS = 6506        # 0.01 cup/s, from the encoder
OUT_MOTOR_TEST_PULSES = 6508      # encoder pulses since the screen opened: does it move at all?

FILL_GREEN = "FILL_GREEN"
FILL_RED = "FILL_RED"
FILL_GREY = "FILL_GREY"
FILL_ORANGE = "FILL_ORANGE"


def key_label(pool, key_name, big, small, big_size=F24x32, colour=BLACK):
    object_id, code = KEYS[key_name]
    items = []
    if big:
        items.append((pool.text(60, 36, big, colour, big_size, CENTER | MIDDLE), 0, 2))
    items.append((pool.text(60, 18, small, BLACK, F6x8 if len(small) > 7 else F8x12, CENTER | MIDDLE), 0, 40))
    pool.key(object_id, code, items, name=key_name)


def potato_icon(pool, w, h):
    """A potato: brown ellipse with darker eyes."""
    body = pool.ellipse(w, h, POTATO, POTATO_DARK, 2)
    eye = pool.ellipse(max(4, w // 10), max(3, h // 10), POTATO_DARK, POTATO_DARK)
    return [(body, 0, 0), (eye, w * 3 // 10, h * 3 // 10), (eye, w * 6 // 10, h // 2), (eye, w * 4 // 10, h * 7 // 10)]


def panel(pool, w, h, title):
    """White panel with a title; returns the items relative to the panel corner."""
    return [(pool.rect(w, h, PANEL, GREY), 0, 0),
            (pool.text(w - 16, 16, title, LABEL, F8x12), 8, 4)]


def offset(items, dx, dy):
    return [(i, x + dx, y + dy) for i, x, y in items]


def header(pool, title):
    return [(pool.rect(480, 44, DARK_GREEN), 0, 0),
            *offset(potato_icon(pool, 40, 28), 8, 8),
            (pool.text(300, 44, title, WHITE, F16x24, LEFT | MIDDLE), 58, 0)]


def setting_row(pool, label, unit, input_id, value, minimum, maximum, scale, decimals, y):
    name = next(n for n, v in globals().items() if n.startswith("IN_") and v == input_id)  # so it goes into the header
    return [(pool.text(240, 32, label, BLACK, F12x16), 16, y),
            (pool.input_number(input_id, 120, 32, value, minimum, maximum, scale, decimals, F16x24, name=name), 256, y),
            (pool.text(80, 32, unit, LABEL, F12x16), 384, y)]


def output_row(pool, label, unit, name, value, scale, decimals, y, offset=0, colour=BLACK):
    """A read-only row; `name` is the id constant's name, so it also goes into the header."""
    return [(pool.text(240, 32, label, BLACK, F12x16), 16, y),
            (pool.number(globals()[name], 120, 32, value, scale, decimals, colour, F16x24, offset=offset, name=name), 256, y),
            (pool.text(80, 32, unit, LABEL, F12x16), 384, y)]


def section_title(pool, title, y):
    return [(pool.text(448, 20, title, DARK_GREEN, F12x16), 16, y), (pool.hline(448, DARK_GREEN, 2), 16, y + 22)]


def build():
    p = Pool()

    p.number_variable(VAR_MOTOR_PWM, 4235, name="VAR_MOTOR_PWM")

    # Attributes the ECU switches between with Change Attribute
    p.names[FILL_GREEN] = p.fill(rgb(0, 4, 0))
    p.names[FILL_RED] = p.fill(RED)
    p.names[FILL_GREY] = p.fill(GREY)
    p.names[FILL_ORANGE] = p.fill(rgb(5, 3, 0))

    # --- Soft keys --------------------------------------------------------------------------
    key_label(p, "KEY_SPACING_UP", "+", "TŐTÁV")
    key_label(p, "KEY_SPACING_DOWN", "-", "TŐTÁV")
    key_label(p, "KEY_RESET_COUNTERS", "0", "NULLÁZ")
    key_label(p, "KEY_SETTINGS", "...", "BEÁLLÍT", F16x24)
    key_label(p, "KEY_SERVICE", "S", "SZERVIZ")
    key_label(p, "KEY_HOME", "<", "VISSZA")
    key_label(p, "KEY_CALIBRATE", "C", "KALIBR.")
    key_label(p, "KEY_ALARM_ACK", "OK", "NYUGTA", F24x32, DARK_GREEN)
    key_label(p, "KEY_CAL_JOG", ">>", "LÉPTET")
    key_label(p, "KEY_CAL_JOG_FINE", ">|", "FINOM")
    key_label(p, "KEY_CAL_ZERO", "0", "NULLA")
    play = p.polygon(20, 24, [(0, 0), (20, 12), (0, 24)], DARK_GREEN, DARK_GREEN)
    stop = p.rect(20, 20, RED, RED)
    p.key(KEYS["KEY_CAL_START_STOP"][0], KEYS["KEY_CAL_START_STOP"][1],
          [(play, 8, 8), (stop, 34, 10), (p.text(60, 18, "START/STOP", BLACK, F6x8, CENTER | MIDDLE), 0, 40)],
          name="KEY_CAL_START_STOP")
    key_label(p, "KEY_CAL_SAVE", "OK", "MENTÉS", F24x32, DARK_GREEN)
    key_label(p, "KEY_TEST_RUN", "P", "PRÓBA")
    key_label(p, "KEY_TEST_SPEED_UP", "+", "km/h")
    key_label(p, "KEY_TEST_SPEED_DOWN", "-", "km/h")
    key_label(p, "KEY_MOTOR_TEST", "M", "MOTOR")
    key_label(p, "KEY_MOTOR_PWM_UP", "+", "PWM")
    key_label(p, "KEY_MOTOR_PWM_DOWN", "-", "PWM")
    run_play = p.polygon(26, 30, [(0, 0), (26, 15), (0, 30)], DARK_GREEN, DARK_GREEN)
    p.key(KEYS["KEY_MOTOR_RUN"][0], KEYS["KEY_MOTOR_RUN"][1],
          [(run_play, 18, 5), (p.text(60, 18, "FORGAT", BLACK, F8x12, CENTER | MIDDLE), 0, 40)],
          bg=rgb(3, 5, 3), name="KEY_MOTOR_RUN")

    k = {name: object_id for name, (object_id, _) in KEYS.items()}
    p.soft_key_mask(SKM_MAIN, [k["KEY_SPACING_UP"], k["KEY_SPACING_DOWN"], k["KEY_RESET_COUNTERS"],
                               NONE, NONE, k["KEY_SETTINGS"]], name="SKM_MAIN")
    p.soft_key_mask(SKM_SETTINGS, [k["KEY_HOME"], NONE, NONE, NONE, NONE, k["KEY_SERVICE"]], name="SKM_SETTINGS")
    p.soft_key_mask(SKM_SERVICE, [k["KEY_HOME"], NONE, k["KEY_CALIBRATE"], k["KEY_TEST_RUN"], k["KEY_MOTOR_TEST"]],
                    name="SKM_SERVICE")
    p.soft_key_mask(SKM_CALIBRATION, [k["KEY_HOME"], k["KEY_CAL_JOG"], k["KEY_CAL_JOG_FINE"], k["KEY_CAL_ZERO"],
                                      k["KEY_CAL_START_STOP"], k["KEY_CAL_SAVE"]], name="SKM_CALIBRATION")
    p.soft_key_mask(SKM_TEST_RUN, [k["KEY_HOME"], k["KEY_TEST_SPEED_UP"], k["KEY_TEST_SPEED_DOWN"], NONE,
                                   k["KEY_CAL_START_STOP"]], name="SKM_TEST_RUN")
    p.soft_key_mask(SKM_MOTOR_TEST, [k["KEY_HOME"], k["KEY_MOTOR_PWM_UP"], k["KEY_MOTOR_PWM_DOWN"], NONE, NONE,
                                     k["KEY_MOTOR_RUN"]], name="SKM_MOTOR_TEST")
    p.soft_key_mask(SKM_ALARM, [k["KEY_ALARM_ACK"]], name="SKM_ALARM")

    # --- Main working screen ---------------------------------------------------------------
    status_box = p.rect(130, 30, rgb(0, 4, 0), WHITE, 2, OBJ_STATUS_BOX, "OBJ_STATUS_BOX")
    status = p.text(130, 30, "DOLGOZIK", WHITE, F12x16, CENTER | MIDDLE, object_id=OUT_STATUS_TEXT, name="OUT_STATUS_TEXT", length=9)

    spacing = panel(p, 464, 132, "Tőtáv") + [
        (p.text(140, 16, "tényleges", LABEL, F8x12), 12, 24),
        (p.number(OUT_ACTUAL_SPACING, 150, 56, 304, 0.1, 1, BLACK, F32x48, name="OUT_ACTUAL_SPACING"), 8, 42),
        (p.text(40, 56, "cm", BLACK, F16x24, LEFT | BOTTOM), 164, 40),
        (p.text(120, 16, "cél", LABEL, F8x12), 236, 28),
        (p.input_number(IN_TARGET_SPACING, 110, 32, 300, 100, 800, 0.1, 1, F16x24, name="IN_TARGET_SPACING"), 236, 44),
        (p.text(48, 32, "cm", LABEL, F12x16, LEFT | BOTTOM), 350, 44),
        (p.text(120, 16, "tő / ha", LABEL, F8x12), 236, 82),
        (p.number(OUT_SEEDS_PER_HA, 110, 32, 44444, 1, 0, BLACK, F16x24, name="OUT_SEEDS_PER_HA"), 236, 98),
        (p.text(80, 16, "sortáv 75 cm", LABEL, F6x8, LEFT | BOTTOM), 350, 112),
    ]
    spacing.append((p.rect(1, 96, GREY), 220, 26))

    speed = panel(p, 228, 92, "Sebesség") + [
        (p.number(OUT_SPEED, 100, 40, 650, 0.01, 1, BLACK, F24x32, name="OUT_SPEED"), 4, 26),
        (p.text(60, 40, "km/h", LABEL, F12x16, LEFT | BOTTOM), 108, 24),
        (p.rect(76, 20, NAVY), 144, 4),
        (p.text(76, 20, "MSS", WHITE, F8x12, CENTER | MIDDLE, object_id=OUT_SPEED_SOURCE, name="OUT_SPEED_SOURCE", length=6), 144, 4),
        (p.text(200, 16, "forrás: Machine Selected Speed", LABEL, F6x8), 8, 72),
    ]

    work = panel(p, 228, 92, "Munkakapcsoló") + [
        (p.ellipse(36, 36, rgb(0, 4, 0), BLACK, 2, OBJ_WORK_SWITCH_LED, "OBJ_WORK_SWITCH_LED"), 14, 32),
        (p.text(120, 40, "LENT", BLACK, F24x32, LEFT | MIDDLE, object_id=OUT_WORK_SWITCH_TEXT, name="OUT_WORK_SWITCH_TEXT", length=5), 62, 30),
        (p.text(212, 16, "gép leengedve", LABEL, F6x8), 62, 72),
    ]

    def metric(label, y):
        return (p.text(80, 20, label, LABEL, F8x12), 8, y)

    motor = panel(p, 464, 92, "Motor") + [
        (p.text(100, 20, "OK", DARK_GREEN, F12x16, LEFT | MIDDLE, object_id=OUT_MOTOR_STATE, name="OUT_MOTOR_STATE", length=8), 60, 2),
        # Speed, PWM and current side by side: more PWM and current for the same speed = the drive got harder
        metric("fordulat", 24),
        (p.number(OUT_MOTOR_RPM, 64, 20, 1450, 1, 0, BLACK, F8x12, name="OUT_MOTOR_RPM"), 186, 24),
        (p.text(40, 20, "1/min", LABEL, F8x12), 256, 24),
        metric("PWM", 46),
        (p.bar(OUT_MOTOR_PWM_BAR, 100, 16, 0, rgb(0, 3, 5), ticks=5, maximum=10000, var=VAR_MOTOR_PWM,
               name="OUT_MOTOR_PWM_BAR"), 80, 48),
        (p.number(OUT_MOTOR_PWM, 64, 20, 0, 0.01, 2, BLACK, F8x12, var=VAR_MOTOR_PWM, name="OUT_MOTOR_PWM"), 186, 46),
        (p.text(40, 20, "%", LABEL, F8x12), 256, 46),
        metric("áram", 68),
        (p.number(OUT_MOTOR_CURRENT, 64, 20, 124, 0.1, 1, BLACK, F8x12, name="OUT_MOTOR_CURRENT"), 186, 68),
        (p.text(40, 20, "A", LABEL, F8x12), 256, 68),
        (p.rect(1, 66, GREY), 296, 22),
        (p.text(160, 20, "pozícióhiba", LABEL, F8x12), 306, 24),
        (p.bar(OUT_POSITION_ERROR_BAR, 150, 18, 54, rgb(5, 3, 0), target=50, name="OUT_POSITION_ERROR_BAR"), 306, 46),
        (p.number(OUT_POSITION_ERROR, 50, 20, 10008, 0.01, 2, BLACK, F8x12, offset=-10000, name="OUT_POSITION_ERROR"), 330, 68),
        (p.text(60, 20, "csésze", LABEL, F8x12), 390, 68),
    ]

    def counter(label, unit, number_id, name, value, scale, decimals, y):
        return [(p.text(110, 18, label, LABEL, F8x12), 8, y),
                (p.number(number_id, 120, 18, value, scale, decimals, BLACK, F12x16, name=name), 100, y),
                (p.text(40, 18, unit, LABEL, F8x12), 226, y)]

    counters = panel(p, 464, 76, "Számlálók") + [
        (p.text(100, 16, "napi", LABEL, F8x12, RIGHT | MIDDLE), 128, 4),
        (p.text(100, 16, "összes", LABEL, F8x12, RIGHT | MIDDLE), 324, 4),
        (p.text(80, 18, "Terület", BLACK, F8x12), 8, 26),
        (p.number(OUT_AREA_DAY, 130, 20, 342, 0.01, 2, BLACK, F12x16, name="OUT_AREA_DAY"), 98, 24),
        (p.text(30, 20, "ha", LABEL, F8x12, LEFT | BOTTOM), 232, 24),
        (p.number(OUT_AREA_TOTAL, 130, 20, 1286, 0.1, 1, BLACK, F12x16, name="OUT_AREA_TOTAL"), 294, 24),
        (p.text(30, 20, "ha", LABEL, F8x12, LEFT | BOTTOM), 428, 24),
        (p.text(80, 18, "Gumó", BLACK, F8x12), 8, 52),
        (p.number(OUT_SEEDS_DAY, 130, 20, 152340, 1, 0, BLACK, F12x16, name="OUT_SEEDS_DAY"), 98, 50),
        (p.text(30, 20, "db", LABEL, F8x12, LEFT | BOTTOM), 232, 50),
        (p.number(OUT_SEEDS_TOTAL, 130, 20, 5712800, 1, 0, BLACK, F12x16, name="OUT_SEEDS_TOTAL"), 294, 50),
        (p.text(30, 20, "db", LABEL, F8x12, LEFT | BOTTOM), 428, 50),
    ]

    p.data_mask(DM_MAIN, SKM_MAIN, header(p, "KRUMPLIÜLTETŐ") + [
        (status_box, 342, 7), (status, 342, 7),
        *offset(spacing, 8, 50),
        *offset(speed, 8, 188),
        *offset(work, 244, 188),
        *offset(motor, 8, 286),
        *offset(counters, 8, 384),
        (p.text(464, 18, "TESZT VERZIÓ", GREY, F6x8, RIGHT | BOTTOM), 8, 460),
    ], name="DM_MAIN")

    # --- Settings ------------------------------------------------------------------------------
    rows = [
        ("Sortáv", "cm", IN_ROW_SPACING, 75, 30, 200, 1, 0),
        ("Sorok száma", "sor", IN_ROW_COUNT, 4, 1, 24, 1, 0),
        ("Tőtáv lépés (+/-)", "cm", IN_SPACING_STEP, 10, 1, 100, 0.1, 1),
        ("Indulási előretolás", "cm", IN_START_ADVANCE, 0, 0, 500, 0.1, 1),
        ("Sebesség-holtsáv", "km/h", IN_SPEED_DEADBAND, 3, 0, 50, 0.1, 1),
    ]
    settings = header(p, "BEÁLLÍTÁSOK") + section_title(p, "Gép", 52)
    for index, row in enumerate(rows):
        settings += setting_row(p, *row, y=82 + index * 38)
    y = 82 + len(rows) * 38
    settings += [(p.text(200, 32, "Munkakapcsoló", BLACK, F12x16), 16, y),
                 (p.input_list(IN_WORK_SWITCH_INVERT, 160, 32, 0,
                               [p.text(160, 32, "NORMÁL", BLACK, F16x24, RIGHT | MIDDLE),
                                p.text(160, 32, "FORDÍTOTT", BLACK, F16x24, RIGHT | MIDDLE)], name="IN_WORK_SWITCH_INVERT"),
                  216, y),
                 (p.text(448, 14, "Leengedett gépnél a főképernyőn LENT legyen; ha FENT, válts FORDÍTOTT-ra.",
                         LABEL, F6x8, LEFT | TOP), 16, y + 36)]
    settings += section_title(p, "Hajtás / jeladó", 326)
    settings += setting_row(p, "Impulzus / csésze", "imp", IN_PULSES_PER_CUP, 12800, 100, 10000000, 0.01, 2, y=356)
    settings.append((p.text(448, 32, "Kalibrációval mérhető: SZERVIZ, majd KALIBR. Kézzel is beírható.", LABEL, F6x8,
                            LEFT | TOP, wrap=True), 16, 394))
    p.data_mask(DM_SETTINGS, SKM_SETTINGS, settings, bg=PANEL, name="DM_SETTINGS")

    # --- Service: controller -------------------------------------------------------------------
    service = header(p, "SZERVIZ") + section_title(p, "Szabályzó", 52)
    controller = [
        ("Kp pozíció", "1/s", IN_KP_POS, 150, 0, 5000, 0.01, 2),
        ("PI Kp", "", IN_PI_KP, 80, 0, 5000, 0.01, 2),
        ("PI Ki", "1/s", IN_PI_KI, 250, 0, 5000, 0.01, 2),
        ("Max. lemaradás", "csésze", IN_MAX_LAG, 15, 1, 100, 0.1, 1),
        ("Áramkorlát", "A", IN_CURRENT_LIMIT, 250, 10, 1000, 0.1, 1),
        ("Lágyindítás", "ms", IN_SOFT_START, 500, 0, 5000, 1, 0),
    ]
    for index, row in enumerate(controller):
        service += setting_row(p, *row, y=82 + index * 38)
    service += section_title(p, "Kalibráció, próbafutás, motorteszt", 316)
    service += [(p.text(448, 18, "KALIBR.: impulzus / csésze mérése N csészén", BLACK, F8x12), 16, 346),
                (p.text(448, 18, "PRÓBA: forgatás mint ültetéskor, adott km/h és tőtáv", BLACK, F8x12), 16, 368),
                (p.text(448, 18, "MOTOR: forgatás fix PWM-mel, amíg a gomb nyomva van", BLACK, F8x12), 16, 390)]
    p.data_mask(DM_SERVICE, SKM_SERVICE, service, bg=PANEL, name="DM_SERVICE")

    # --- Calibration: pulses per cup over N cups -------------------------------------------------
    # 1. JOG / JOG FINE until a cup is at the mark, ZERO.  2. START: turns slowly, stops by itself near N - 1/2 cup
    # (with an old value) or on STOP.  3. JOG FINE until cup N is at the mark, SAVE: pulses / N.
    # Always approach the mark forwards (backlash); after an overshoot go back past it and come forwards again.
    steps = [
        (OBJ_CAL_STEP1, "OBJ_CAL_STEP1", FILL_ORANGE, "Ráállás", "LÉPTET / FINOM: egy csésze a jelhez, majd NULLA"),
        (OBJ_CAL_STEP2, "OBJ_CAL_STEP2", FILL_GREY, "Forgatás", "START: lassan forog N csészényit, STOP megállítja"),
        (OBJ_CAL_STEP3, "OBJ_CAL_STEP3", FILL_GREY, "Befejezés", "FINOM: az N-edik csésze a jelhez, majd MENTÉS"),
    ]
    calibration = header(p, "KALIBRÁCIÓ")
    for index, (object_id, name, fill, title, hint) in enumerate(steps):
        y = 52 + index * 44
        line = p.line(BLACK, 2)
        circle = p.add(object_id, u8(15) + u16(line) + u16(30) + u16(30) + u8(0) + u8(0) + u8(0) + u16(p.names[fill]) + u8(0),
                       refs=[line, p.names[fill]], name=name)
        calibration += [
            (circle, 16, y + 4),
            (p.text(30, 30, str(index + 1), WHITE, F12x16, CENTER | MIDDLE), 16, y + 4),
            (p.text(400, 18, title, BLACK, F12x16), 58, y + 2),
            (p.text(400, 14, hint, LABEL, F6x8), 58, y + 22),
        ]
    calibration += [
        (p.rect(448, 32, rgb(5, 5, 3), rgb(5, 3, 0), 2), 16, 186),
        (p.text(440, 32, "Állíts egy csészét a jelhez, majd NULLA!", BLACK, F8x12, CENTER | MIDDLE,
                object_id=OUT_CAL_MESSAGE, name="OUT_CAL_MESSAGE", length=40), 20, 186),
        *setting_row(p, "Csészék száma (N)", "db", IN_CAL_CUPS, 20, 10, 100, 1, 0, y=226),
        *output_row(p, "Számolt impulzus", "imp", "OUT_CAL_PULSES", 2567, 1, 0, y=262),
        *output_row(p, "Megtett csésze kb.", "db", "OUT_CAL_CUPS_DONE", 201, 0.1, 1, y=298),
        *output_row(p, "Új impulzus / csésze", "imp", "OUT_CAL_NEW", 12835, 0.01, 2, y=334, colour=DARK_GREEN),
        *output_row(p, "Eddigi imp. / csésze", "imp", "OUT_CAL_OLD", 12800, 0.01, 2, y=370),
        *output_row(p, "Eltérés", "%", "OUT_CAL_DEVIATION", 100027, 0.01, 2, y=406, offset=-100000),
        (p.text(448, 20, "Csak álló, felemelt gépnél. A jelhez mindig előre haladva állj rá.",
                LABEL, F6x8, LEFT | MIDDLE), 16, 446),
    ]
    p.data_mask(DM_CALIBRATION, SKM_CALIBRATION, calibration, bg=PANEL, name="DM_CALIBRATION")

    # --- Test run: the motor runs as in the field, at a target speed and spacing -----------------
    # START: soft start, then the full controller (feed forward + position loop + PI) follows a simulated distance
    # d += v * dt. +/- km/h changes the speed by 0.5 km/h while running. STOP: stops as on lifting the planter.
    def pair_row(label, unit, target_id, target_name, actual_id, actual_name, target, actual, scale, decimals, y):
        return [(p.text(180, 28, label, BLACK, F12x16), 16, y),
                (p.number(target_id, 100, 28, target, scale, decimals, LABEL, F12x16, name=target_name), 196, y),
                (p.number(actual_id, 110, 28, actual, scale, decimals, BLACK, F16x24, name=actual_name), 300, y),
                (p.text(56, 28, unit, LABEL, F8x12), 416, y)]

    def out_row(label, unit, name, value, scale, decimals, y, offset=0, colour=BLACK):
        return [(p.text(280, 28, label, BLACK, F12x16), 16, y),
                (p.number(globals()[name], 110, 28, value, scale, decimals, colour, F16x24, offset=offset, name=name), 300, y),
                (p.text(56, 28, unit, LABEL, F8x12), 416, y)]

    test = header(p, "PRÓBAFUTÁS") + section_title(p, "Beállítás", 52)
    test += setting_row(p, "Cél sebesség", "km/h", IN_TEST_SPEED, 60, 5, 200, 0.1, 1, y=80)
    test += setting_row(p, "Cél tőtáv", "cm", IN_TEST_SPACING, 300, 100, 800, 0.1, 1, y=116)
    test += section_title(p, "Futás", 156)
    test += [
        (p.text(100, 16, "cél", LABEL, F8x12, RIGHT | MIDDLE), 196, 182),
        (p.text(110, 16, "tényleges", LABEL, F8x12, RIGHT | MIDDLE), 300, 182),
        *pair_row("Csésze / s", "1/s", OUT_TEST_CUPS_TARGET, "OUT_TEST_CUPS_TARGET", OUT_TEST_CUPS_ACTUAL,
                  "OUT_TEST_CUPS_ACTUAL", 556, 553, 0.01, 2, y=198),
        *pair_row("Fordulat", "1/min", OUT_TEST_RPM_TARGET, "OUT_TEST_RPM_TARGET", OUT_TEST_RPM_ACTUAL,
                  "OUT_TEST_RPM_ACTUAL", 1400, 1392, 1, 0, y=228),
        (p.text(80, 28, "PWM", BLACK, F12x16), 16, 258),
        (p.bar(OUT_TEST_PWM_BAR, 150, 18, 0, rgb(0, 3, 5), ticks=5, maximum=10000, var=VAR_MOTOR_PWM,
               name="OUT_TEST_PWM_BAR"), 140, 263),
        (p.number(OUT_TEST_PWM, 110, 28, 0, 0.01, 2, BLACK, F16x24, var=VAR_MOTOR_PWM, name="OUT_TEST_PWM"), 300, 258),
        (p.text(56, 28, "%", LABEL, F8x12), 416, 258),
        *out_row("Áram", "A", "OUT_TEST_CURRENT", 118, 0.1, 1, y=288),
        *out_row("Pozícióhiba", "csésze", "OUT_TEST_POSITION_ERROR", 10004, 0.01, 2, y=318, offset=-10000),
        *out_row("Megtett út (szimulált)", "m", "OUT_TEST_DISTANCE", 1253, 0.1, 1, y=348),
        *out_row("Becsült max. sebesség", "km/h", "OUT_TEST_MAX_SPEED", 142, 0.1, 1, y=378, colour=DARK_GREEN),
        (p.rect(448, 30, rgb(5, 5, 3), rgb(5, 3, 0), 2), 16, 414),
        (p.text(440, 30, "START: indul, mint ültetéskor", BLACK, F8x12, CENTER | MIDDLE,
                object_id=OUT_TEST_MESSAGE, name="OUT_TEST_MESSAGE", length=40), 20, 414),
        (p.text(448, 20, "Csak álló, felemelt gépnél. Üres tartállyal, vagy fogd fel a gumót.",
                LABEL, F6x8, LEFT | MIDDLE), 16, 450),
    ]
    p.data_mask(DM_TEST_RUN, SKM_TEST_RUN, test, bg=PANEL, name="DM_TEST_RUN")

    # --- Motor test: fixed PWM while RUN is held, no controller -----------------------------------
    # For finding the minimum PWM: raise the PWM until the motor starts on RUN. The work switch is ignored here.
    # The ECU outputs IN_MOTOR_TEST_PWM while KEY_MOTOR_RUN is pressed or held and stops on released, on a missing
    # held message (> 500 ms) and on leaving the screen. There is no current limit: the MOT9 current is not measured.
    motor_test = header(p, "MOTORTESZT") + section_title(p, "Beállítás", 52)
    motor_test += setting_row(p, "PWM (FORGAT-kor)", "%", IN_MOTOR_TEST_PWM, 200, 0, 1000, 0.1, 1, y=80)
    motor_test.append((p.text(448, 14, "PWM +/-: 1 % lépés. Növeld, amíg FORGAT-ra elindul: az a minimum PWM.",
                              LABEL, F6x8, LEFT | TOP), 16, 116))
    motor_test += section_title(p, "Motor", 140)
    motor_test += [
        (p.ellipse(36, 36, GREY, BLACK, 2, OBJ_MOTOR_TEST_LED, "OBJ_MOTOR_TEST_LED"), 16, 172),
        (p.text(200, 40, "ÁLL", BLACK, F24x32, LEFT | MIDDLE, object_id=OUT_MOTOR_TEST_STATE,
                name="OUT_MOTOR_TEST_STATE", length=8), 64, 170),
        (p.text(80, 28, "PWM", BLACK, F12x16), 16, 222),
        (p.bar(OUT_MOTOR_TEST_PWM_BAR, 150, 18, 0, rgb(0, 3, 5), ticks=5, maximum=10000, var=VAR_MOTOR_PWM,
               name="OUT_MOTOR_TEST_PWM_BAR"), 140, 227),
        (p.number(OUT_MOTOR_TEST_PWM, 110, 28, 0, 0.01, 2, BLACK, F16x24, var=VAR_MOTOR_PWM,
                  name="OUT_MOTOR_TEST_PWM"), 300, 222),
        (p.text(56, 28, "%", LABEL, F8x12), 416, 222),
        *out_row("Jeladó", "imp/s", "OUT_MOTOR_TEST_HZ", 0, 1, 0, y=262),
        *out_row("Impulzus", "imp", "OUT_MOTOR_TEST_PULSES", 0, 1, 0, y=302),
        *out_row("Csésze / s", "1/s", "OUT_MOTOR_TEST_CUPS", 0, 0.01, 2, y=342),
        (p.rect(448, 30, rgb(5, 5, 3), rgb(5, 3, 0), 2), 16, 400),
        (p.text(440, 30, "Csak addig forog, amíg a FORGAT nyomva van", BLACK, F8x12, CENTER | MIDDLE), 20, 400),
        (p.text(448, 20, "A munkakapcsolót nem figyeli. Fix PWM: nincs szabályzó, nincs áramkorlát.",
                LABEL, F6x8, LEFT | MIDDLE), 16, 440),
    ]
    p.data_mask(DM_MOTOR_TEST, SKM_MOTOR_TEST, motor_test, bg=PANEL, name="DM_MOTOR_TEST")

    # --- Alarms ------------------------------------------------------------------------------
    triangle = p.polygon(120, 104, [(60, 0), (120, 104), (0, 104)], YELLOW, BLACK, 3)
    bang = p.text(120, 80, "!", BLACK, F48x64, CENTER | BOTTOM)

    def alarm(object_id, name, title, lines, priority=0):
        p.alarm_mask(object_id, SKM_ALARM, [
            (triangle, 180, 40), (bang, 180, 60),
            (p.text(448, 48, title, WHITE, F24x32, CENTER | MIDDLE), 16, 170),
            (p.rect(448, 160, PANEL, BLACK, 2), 16, 236),
            (p.text(424, 144, lines, BLACK, F12x16, LEFT | TOP, wrap=True), 28, 248),
            (p.text(448, 24, "A motor áll. Nyugtázás: OK", WHITE, F8x12, CENTER | MIDDLE), 16, 420),
        ], priority=priority, name=name)

    alarm(AM_JAM, "AM_JAM", "ELAKADÁS",
          "Nagy PWM mellett nem jön impulzus a jeladóról.\r\n\r\nEllenőrizd a csészesort és a hajtást!")
    alarm(AM_LAG, "AM_LAG", "NAGY LEMARADÁS",
          "A pozícióhiba tartósan elérte a max. lemaradást.\r\n\r\nA többlet eldobva. Csökkentsd a sebességet!", priority=1)
    alarm(AM_NO_SPEED, "AM_NO_SPEED", "NINCS SEBESSÉGJEL",
          "Sem MSS, sem Ground, sem Wheel sebesség nem érkezik a buszon.\r\n\r\nEllenőrizd a traktor ISOBUS csatlakozását!")
    alarm(AM_MOTOR, "AM_MOTOR", "MOTOR HIBA",
          "Túláram vagy motormeghajtó hiba.\r\n\r\nEllenőrizd a motort és a vezetékeket!")

    # --- Working set: designator shown in the VT's working set list -------------------------
    p.working_set(DM_MAIN, [*offset(potato_icon(p, 44, 32), 8, 6),
                            (p.text(60, 16, "KRUMPLI", DARK_GREEN, F8x12, CENTER | MIDDLE), 0, 42)])
    return p


def write_header(p, data, path):
    def section(title, names):
        lines = [f"\t// {title}"]
        for n in names:
            lines.append(f"\tconstexpr std::uint16_t {n} = {p.names[n]};")
        return lines

    var_names = [n for n in p.names if n.startswith(("IN_", "OUT_", "OBJ_", "VAR_"))]
    var_names.sort(key=lambda n: p.names[n])
    out = [
        "// Generated by tools/make_pool.py, do not edit.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace krumpli_pool",
        "{",
        "\t// Changes with the pool, so a terminal never shows an old one it has stored",
        f'\tconstexpr char POOL_VERSION[] = "K{hashlib.sha256(data).hexdigest()[:6].upper()}";',
        *section("Masks", ["DM_MAIN", "DM_SETTINGS", "DM_SERVICE", "DM_CALIBRATION", "DM_TEST_RUN", "DM_MOTOR_TEST", "AM_JAM", "AM_LAG",
                           "AM_NO_SPEED", "AM_MOTOR"]),
        *section("Soft key masks", ["SKM_MAIN", "SKM_SETTINGS", "SKM_SERVICE", "SKM_CALIBRATION", "SKM_TEST_RUN",
                                    "SKM_MOTOR_TEST", "SKM_ALARM"]),
        *section("Soft keys (object ids)", list(KEYS)),
        "\t// Soft key codes (Soft Key Activation message)",
        *[f"\tconstexpr std::uint8_t {n}_CODE = {code};" for n, (_, code) in KEYS.items()],
        *section("Fill attributes for Change Attribute (status box, work switch LED, calibration steps, motor test LED)",
                 [FILL_GREEN, FILL_RED, FILL_GREY, FILL_ORANGE]),
        *section("Runtime values", var_names),
        "} // namespace krumpli_pool",
        "",
    ]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(out), encoding="utf-8", newline="\n")


def main():
    p = build()
    data = p.build()
    iop = ROOT / "pool" / "krumpliulteto.iop"
    iop.parent.mkdir(parents=True, exist_ok=True)
    iop.write_bytes(data)
    write_header(p, data, ROOT / "include" / "krumpli_pool_ids.hpp")
    print(f"Wrote {iop} ({len(data)} bytes, {len(p.objects)} objects)")


if __name__ == "__main__":
    main()
