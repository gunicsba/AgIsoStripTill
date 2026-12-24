"""Builds the strip-till VT object pools (Hungarian and English) and the C++ headers.

    python tools/make_pool.py

Writes:
    pool/strip_till_hu.iop, pool/strip_till_en.iop   the object pools, same object ids
    include/pool_ids.hpp                             object ids and key codes
    include/pool_data.hpp                            both pools as C arrays, compiled into the ECU

Layout: data masks 480 x 480, soft keys 60 x 60; AgIsoStack++ rescales the pool to the VT's real size.
Draw it with vt-render (tools/render.sh or .bat) to see every screen as PNG, without a CAN bus.
"""

import math
import pathlib

from vt_pool import *  # noqa: F403

ROOT = pathlib.Path(__file__).resolve().parents[1]
CIRCUITS, ANALOGS, OUTPUTS = 3, 4, 10
YOFF = -50000  # offset of the signed geometry values

IDS = {}
KEYS = {}
BUTTONS = {}
_ids = iter(range(6000, 9000))


def oid(name):
    if name not in IDS:
        IDS[name] = next(_ids)
    return IDS[name]


MASKS = {"DM_MAIN": 1000, "DM_CAL": 1001, "DM_OUT": 1002, "DM_TEST": 1003, "DM_BUS": 1004, "DM_GEO": 1005, "AM_FAULT": 1100, "AM_SPEED": 1101}
KEY_NAMES = ["KEY_ONOFF", "KEY_CAL", "KEY_OUT", "KEY_TEST", "KEY_BUS", "KEY_GEO", "KEY_HOME", "KEY_PREV", "KEY_NEXT",
             "KEY_ZERO", "KEY_TEST_ONOFF", "KEY_ALL_OFF", "KEY_DDOP", "KEY_ACK"]
FIRST_BUTTON_CODE = 21  # the +/- buttons on the main screen: minus 1, plus 1, minus 2, ...

HU = dict(
    title="Strip-till", on="BE/KI", cal="Bemenet", out="Kimenet", test="Teszt", bus="Buszadat", geo="Geometria", home="Vissza",
    prev="Balra", next="Jobbra", zero="Nullázás", all_off="Mind 0", ddop="TC-nek", ack="Nyugta",
    circuits=["1 Kocsi", "2 Sávtisztító", "3 Lezáró"], target="CÉL", actual="AKT", output="Kimenet",
    supply="Betáp", speed="Sebesség", pto="TLT", revs="Ford/m²", rpm="1/min", work="Munkahelyzet", area="Terület",
    cal_title="Analóg bemenet", raw="Mért jel", value="Nyomás", offset="Nullpont (offset)", div="Osztó: mV / bar",
    fine="0,1 bar kijelzés", low="Hiba ez alatt", high="Hiba e fölött", delay="Hiba késleltetés",
    out_title="Kimenet", sensor="Nyomásbemenet (AIN)", channel="Kimenet száma", mode="Szelep típusa",
    modes=["Arányos PWM", "Kétirányú", "Impulzus"], kp="Arány (Kp)", ki="Integrálás (Ki)", db="Holtsáv",
    pmin="PWM minimum", pmax="PWM maximum", pulse="Impulzus, 100 ms %-a", wait="Szünet utána",
    test_title="Teszt", t_out="Kimenetek", t_in="Bemenetek", hint="Csak álló gépnél, KI állapotban. 60 s után leáll.",
    bus_title="Traktor üzenetek", gspeed="Radar / GPS sebesség", wspeed="Kerék sebesség", mspeed="Gép által választott",
    rpto="TLT hátul", fpto="TLT elöl", rhitch="Hátsó függesztés", used="Használt sebesség", tc="Task Controller",
    geo_title="Gép geometria", rows="Sorok száma", spacing="Sortáv", width="Munkaszélesség", conn="Csatlakozás",
    conns=["3 pont, függ.", "3 pont, félf.", "Vonórúd", "Gömbfej"], x="Hátra: csatlakozástól", y="Oldalra (jobb +)",
    worksrc="Munkahelyzet jele", works=["Mindig", "WORK1 kapcs.", "Függesztés"], geo_hint="Módosítás után: TC-nek gomb",
    alarm="HIBA", no_speed="NINCS SEBESSÉGJEL", no_speed_1="A traktor nem küldi.", no_speed_2="A szabályzás megy tovább.",
    off="KI", lang="hu")
EN = dict(
    title="Strip-till", on="ON/OFF", cal="Inputs", out="Outputs", test="Test", bus="Bus data", geo="Geometry", home="Back",
    prev="Left", next="Right", zero="Set zero", all_off="All 0", ddop="To TC", ack="ACK",
    circuits=["1 Carriage", "2 Row cleaner", "3 Closer"], target="TARGET", actual="ACTUAL", output="Output",
    supply="Supply", speed="Speed", pto="PTO", revs="Revs/m²", rpm="rpm", work="Work state", area="Area",
    cal_title="Analog input", raw="Measured signal", value="Pressure", offset="Zero point (offset)", div="Divisor: mV / bar",
    fine="0.1 bar display", low="Fault below", high="Fault above", delay="Fault delay",
    out_title="Output", sensor="Pressure input (AIN)", channel="Output number", mode="Valve type",
    modes=["Prop. PWM", "Two-way", "Timed"], kp="Gain (Kp)", ki="Integral (Ki)", db="Deadband",
    pmin="PWM minimum", pmax="PWM maximum", pulse="Pulse (of 100 ms)", wait="Pause after it",
    test_title="Test", t_out="Outputs", t_in="Inputs", hint="Only at standstill and OFF. Stops after 60 s.",
    bus_title="Tractor messages", gspeed="Radar / GPS speed", wspeed="Wheel speed", mspeed="Machine selected",
    rpto="Rear PTO", fpto="Front PTO", rhitch="Rear hitch", used="Speed in use", tc="Task Controller",
    geo_title="Implement geometry", rows="Number of rows", spacing="Row spacing", width="Working width", conn="Connection",
    conns=["3-pt mounted", "3-pt semi-m.", "Drawbar", "Ball hitch"], x="Back from connection", y="Sideways (right +)",
    worksrc="Work state source", works=["Always", "WORK1 switch", "Rear hitch"], geo_hint="After a change press To TC",
    alarm="FAULT", no_speed="NO SPEED SIGNAL", no_speed_1="The tractor sends none.", no_speed_2="The control keeps running.",
    off="OFF", lang="en")


def smooth(points, steps=5):
    """A closed curve through the points (Catmull-Rom)."""
    result = []
    for i in range(len(points)):
        a, b, c, d = (points[(i + k) % len(points)] for k in (-1, 0, 1, 2))
        for n in range(steps):
            t = n / steps
            result.append(tuple(0.5 * (2 * b[k] + (c[k] - a[k]) * t + (2 * a[k] - 5 * b[k] + 4 * c[k] - d[k]) * t * t +
                                       (3 * b[k] - a[k] - 3 * c[k] + d[k]) * t ** 3) for k in (0, 1)))
    return result


def row_unit(p):
    """Side view of one row unit. The three cylinders CYL1-3 get the colour of their circuit's state from the ECU.

    The coordinates are those of a 600 x 340 side view of the machine, front on the left.
    """
    X, Y = 0.6, 0.5  # a bit wider than in reality, the screen has more room sideways
    frame, edge = rgb(5, 1, 0), rgb(2, 0, 0)
    steel, shine, rubber = rgb(2, 2, 2), rgb(3, 3, 3), rgb(1, 1, 1)
    items = []

    def place(x, y):
        return 186 + (x - 75) * X, 340 + (y - 18) * Y

    def shape(points, colour, line, name=None):  # points on the screen
        x0, y0 = (int(min(q[k] for q in points)) for k in (0, 1))
        local = [(round(x - x0), round(y - y0)) for x, y in points]
        local = [q for i, q in enumerate(local) if q != local[i - 1]]
        w, h = (max(q[k] for q in local) + 1 for k in (0, 1))
        items.append((p.polygon(w, h, local, colour, line, object_id=name and oid(name), name=name), x0, y0))

    def body(points, colour=frame, line=edge, curved=True):
        shape([place(*q) for q in (smooth(points) if curved else points)], colour, line)

    def beam(start, end, width, colour, line=BLACK, name=None):
        (x1, y1), (x2, y2) = place(*start), place(*end)
        length = math.hypot(x2 - x1, y2 - y1)
        nx, ny = (y2 - y1) / length * width / 2, (x1 - x2) / length * width / 2
        shape([(x1 + nx, y1 + ny), (x2 + nx, y2 + ny), (x2 - nx, y2 - ny), (x1 - nx, y1 - ny)], colour, line, name)

    def disc(x, y, *rings):  # (diameter, colour, line) on the screen, from the outside
        cx, cy = place(x, y)
        for size, fill, line in rings:
            items.append((p.ellipse(size, size, fill, line), round(cx - size / 2), round(cy - size / 2)))

    def toothed(x, y, outer, inner, teeth, slant, colour):
        cx, cy = place(x, y)
        points = []
        for i in range(teeth):
            for turn, r in ((0, inner), (slant, outer), (slant + 0.35, outer), (0.5, inner)):
                angle = 2 * math.pi * (i + turn) / teeth
                points.append((cx + r / 2 * math.cos(angle), cy + r / 2 * math.sin(angle)))
        shape(points, colour, BLACK)

    def spring(start, end, width, coils):
        beam(start, end, 3, steel)
        for i in range(coils):
            x, y = (start[k] + (end[k] - start[k]) * (i + 0.5) / coils for k in (0, 1))
            dx, dy = (end[k] - start[k] for k in (0, 1))
            length = math.hypot(dx, dy)
            beam((x - dy / length * width, y + dx / length * width), (x + dy / length * width, y - dx / length * width), 2, rubber)

    def hose(points, colour):
        line = []
        for i in range(len(points) - 1):
            a, b, c, d = (points[min(max(i + k, 0), len(points) - 1)] for k in (-1, 0, 1, 2))
            line += smooth([a, b, c, d])[5:10]
        line = [place(*q) for q in line + [points[-1]]]
        shape(line + [(x, y + 1) for x, y in line[::-1]], colour, colour)

    def cylinder(number, start, middle, end, label):
        beam(middle, end, 5, SILVER)  # rod
        beam(start, middle, 14, GREY, name=f"CYL{number}")
        for pin in (start, end):
            disc(*pin, (7, SILVER, BLACK))
        x, y = place(*label)
        items.append((p.text(12, 16, str(number), BLACK, F12x16, CENTER | MIDDLE), round(x - 6), round(y - 8)))

    # Behind the frame
    disc(166, 222, (52, steel, BLACK), (42, steel, shine), (12, frame, edge))  # opening disc
    body([(326, 140), (346, 140), (348, 245), (338, 270), (322, 290), (302, 290), (322, 266), (328, 240)], steel, BLACK, False)  # tine
    beam((292, 50), (334, 140), 5, steel)
    # Parallelogram and headstock
    beam((112, 52), (205, 52), 9, frame, edge)
    beam((112, 98), (205, 98), 9, frame, edge)
    body([(96, 38), (120, 38), (120, 48), (110, 54), (110, 96), (122, 102), (122, 110), (102, 110), (96, 100)], frame, edge, False)
    beam((100, 28), (122, 28), 7, shine)  # valve block
    spring((108, 134), (186, 144), 8, 9)
    # Frame, with its window
    body([(194, 44), (222, 42), (262, 56), (306, 80), (345, 100), (372, 124), (402, 132), (440, 128), (474, 148), (492, 182), (498, 222),
          (482, 226), (470, 188), (446, 160), (412, 156), (384, 162), (340, 158), (290, 164), (240, 170), (180, 174), (110, 176), (98, 164),
          (112, 154), (160, 154), (196, 140), (204, 112), (194, 80)])
    body([(222, 66), (250, 72), (290, 94), (318, 112), (312, 126), (270, 132), (232, 140), (218, 126), (222, 96)], BACKGROUND, edge)
    # Tools in front of it
    disc(122, 212, (45, rubber, BLACK), (35, steel, shine), (25, rubber, BLACK), (9, SILVER, BLACK))  # gauge wheel
    toothed(263, 227, 38, 30, 16, 0.1, steel)  # row cleaner
    disc(263, 227, (12, frame, edge), (5, SILVER, BLACK))
    body([(238, 158), (256, 156), (272, 184), (290, 200), (284, 212), (266, 204), (248, 186)])
    spring((246, 116), (246, 160), 7, 6)
    disc(366, 208, (52, steel, BLACK), (42, steel, shine), (30, steel, shine))  # side disc
    body([(358, 80), (374, 80), (376, 206), (366, 216), (356, 206)], frame, edge, False)
    disc(366, 206, (7, SILVER, BLACK))
    toothed(488, 220, 50, 32, 16, 0.75, rubber)  # press wheel
    disc(488, 220, (34, rubber, BLACK), (24, BACKGROUND, BLACK), (10, frame, edge))
    body([(476, 160), (488, 170), (497, 220), (488, 228), (480, 220)])
    beam((470, 116), (468, 148), 6, frame, edge)
    for bolt in ((205, 52), (205, 98), (112, 52), (112, 98), (330, 128), (400, 144), (206, 158)):
        disc(*bolt, (6, SILVER, BLACK))
    hose([(116, 26), (170, 16), (212, 26), (226, 44)], BLACK)
    hose([(104, 30), (92, 60), (104, 84), (124, 92)], BLACK)
    hose([(300, 70), (350, 72), (376, 96), (388, 106)], BLUE)  # air
    cylinder(1, (124, 92), (166, 72), (196, 56), (74, 74))  # hydraulic: carriage
    cylinder(2, (226, 44), (274, 82), (308, 112), (276, 40))  # hydraulic: row cleaner
    cylinder(3, (386, 106), (442, 112), (470, 116), (420, 78))  # air: closer
    return items


def build(t):
    p = Pool()
    L = LEFT | MIDDLE
    C = CENTER | MIDDLE
    p.names["FILL_GREEN"], p.names["FILL_RED"] = p.fill(rgb(0, 4, 0)), p.fill(RED)
    p.names["FILL_GREY"], p.names["FILL_ORANGE"] = p.fill(GREY), p.fill(rgb(5, 3, 0))

    def header(title, extra=()):
        return [(p.rect(480, 40, DARK_GREEN), 0, 0), (p.text(300, 40, title, WHITE, F16x24, L), 10, 0), *extra]

    def string(name, w, h, sample, size=F12x16, colour=BLACK, just=L):
        return p.text(w, h, sample, colour, size, just, object_id=oid(name), name=name)

    def num(name, w, h, value, scale, dec, size=F16x24, colour=BLACK, off=0):
        return p.number(oid(name), w, h, value, scale, dec, colour, size, offset=off, name=name)

    def inp(name, w, h, value, lo, hi, scale, dec, size=F16x24, off=0):
        return p.input_number(oid(name), w, h, value, lo, hi, scale, dec, size, offset=off, name=name)

    def lst(name, w, h, value, texts):
        items = [p.text(w, h, x, BLACK, F12x16, L) for x in texts]
        return p.input_list(oid(name), w, h, value, items, name=name)

    def row(y, label, obj, unit="", x=300):
        return [(p.text(x - 20, 32, label, BLACK, F12x16, L), 12, y), (obj, x, y), (p.text(60, 32, unit, LABEL, F12x16, L), 418, y)]

    # --- Main ------------------------------------------------------------------------------
    m = header(t["title"], [(p.rect(170, 30, GREY, object_id=oid("OBJ_STATUS"), name="OBJ_STATUS"), 302, 5),
                            (string("STR_STATUS", 170, 30, t["off"].ljust(10), F16x24, WHITE, C), 302, 5)])
    for i in range(CIRCUITS):
        y = 44 + i * 74
        m += [(p.rect(468, 71, PANEL, GREY), 6, y),
              (p.text(160, 24, t["circuits"][i], BLACK, F12x16, L), 14, y + 1),
              (p.ellipse(22, 22, GREY, BLACK, 1, object_id=oid(f"LED_C{i + 1}"), name=f"LED_C{i + 1}"), 16, y + 42),
              (num(f"OUT_DUTY{i + 1}", 60, 24, 100, 1.0, 0, F12x16, off=-100), 40, y + 41), (p.text(20, 24, "%", LABEL, F12x16, L), 102, y + 41),
              (p.text(86, 18, t["target"], LABEL, F12x16, C), 176, y + 5),
              (inp(f"IN_TARGET{i + 1}", 86, 44, 600, 0, 2500, 0.1, 1, F16x24), 176, y + 26),
              (p.text(120, 18, t["actual"], LABEL, F12x16, C), 312, y + 5),
              (num(f"OUT_ACTUAL{i + 1}", 120, 44, 598, 0.1, 1, F24x32, off=0), 312, y + 26), (p.text(38, 44, "bar", LABEL, F12x16, L), 435, y + 26)]
        for k, (what, sign, x) in enumerate((("MINUS", "-", 126), ("PLUS", "+", 264))):
            name, code = f"BTN_{what}{i + 1}", FIRST_BUTTON_CODE + i * 2 + k
            BUTTONS[name] = code
            m += [(p.button(oid(name), 48, 44, code, [(p.text(40, 36, sign, BLACK, F24x32, C), 0, 0)], name=name), x, y + 26)]
    tiles = [("OUT_SUPPLY", t["supply"], "bar", 1800, 0.1, 1), ("OUT_SPEED", t["speed"], "km/h", 80, 0.1, 1),
             ("OUT_PTO", t["pto"], t["rpm"], 0, 1.0, 0), ("OUT_REVS", t["revs"], "", 0, 0.01, 2)]
    for i, (name, label, unit, v, s, d) in enumerate(tiles):
        x = 6 + i * 118
        m += [(p.rect(114, 66, PANEL, GREY), x, 267), (p.text(106, 16, label, LABEL, F8x12, L), x + 5, 270),
              (num(name, 102, 26, v, s, d, F16x24), x + 5, 287), (p.text(102, 14, unit, LABEL, F8x12, RIGHT | MIDDLE), x + 5, 315)]
    m += [(p.text(150, 22, t["work"], LABEL, F12x16, L), 12, 346), (string("STR_WORK", 60, 22, "-".ljust(4), F16x24), 12, 370),
          (p.text(100, 22, t["area"], LABEL, F12x16, L), 12, 414), (num("OUT_AREA", 90, 26, 0, 0.01, 2, F16x24), 12, 438),
          (p.text(30, 26, "ha", LABEL, F12x16, L), 108, 438)]
    m += row_unit(p)
    # --- Analog calibration ----------------------------------------------------------------
    cal = header(t["cal_title"], [(string("STR_CAL_CH", 160, 40, "AIN0".ljust(10), F16x24, YELLOW), 310, 0)])
    rows = [(t["raw"], num("OUT_CAL_RAW", 110, 32, 0, 1.0, 0), "mV"), (t["value"], num("OUT_CAL_VALUE", 110, 32, 10000, 0.1, 1, colour=BLUE, off=-10000), "bar"),
            (t["offset"], inp("IN_CAL_OFFSET", 110, 32, 500, 0, 5000, 1.0, 0), "mV"),
            (t["div"], inp("IN_CAL_DIV", 110, 32, 160, 1, 50000, 0.1, 1), ""),
            (t["fine"], p.input_boolean(oid("IN_CAL_FINE"), 32, 1, name="IN_CAL_FINE"), "")]
    for i, (a, o, u) in enumerate(rows):
        cal += row(50 + i * 44, a, o, u)
    for i, (k, lab, v) in enumerate((("LOW", t["low"], 0), ("HIGH", t["high"], 2200))):
        y = 282 + i * 50
        cal += [(p.rect(468, 46, PANEL, GREY), 6, y), (p.input_boolean(oid(f"IN_CAL_{k}_EN"), 32, 0, name=f"IN_CAL_{k}_EN"), 14, y + 7),
                (p.text(240, 32, lab, RED if k == "HIGH" else MAROON, F12x16, L), 54, y + 7), (inp(f"IN_CAL_{k}", 110, 32, v, 0, 5000, 0.1, 1), 300, y + 7),
                (p.text(48, 32, "bar", LABEL, F12x16, L), 418, y + 7)]
    cal += row(392, t["delay"], inp("IN_CAL_DELAY", 110, 32, 20, 0, 600, 0.1, 1), "s")
    # --- Output settings -------------------------------------------------------------------
    out = header(t["out_title"], [(string("STR_OUT_CH", 216, 40, t["circuits"][0].ljust(13), F16x24, YELLOW), 258, 0)])
    rows = [(t["mode"], lst("IN_MODE", 170, 32, 0, t["modes"]), ""), (t["channel"], inp("IN_CHANNEL", 110, 32, 9, 1, OUTPUTS, 1.0, 0), ""),
            (t["sensor"], inp("IN_SENSOR", 110, 32, 0, 0, ANALOGS - 1, 1.0, 0), ""), (t["kp"], inp("IN_KP", 110, 32, 40, 0, 100, 1.0, 0), ""),
            (t["ki"], inp("IN_KI", 110, 32, 30, 0, 100, 1.0, 0), ""), (t["db"], inp("IN_DB", 110, 32, 10, 0, 200, 0.1, 1), "bar"),
            (t["pmin"], inp("IN_PMIN", 110, 32, 20, 0, 100, 1.0, 0), "%"), (t["pmax"], inp("IN_PMAX", 110, 32, 100, 0, 100, 1.0, 0), "%"),
            (t["pulse"], inp("IN_PULSE", 110, 32, 50, 0, 100, 1.0, 0), "%"), (t["wait"], inp("IN_WAIT", 110, 32, 400, 0, 10000, 1.0, 0), "ms")]
    for i, (a, o, u) in enumerate(rows):
        out += row(50 + i * 42, a, o, u)
    # --- Test ------------------------------------------------------------------------------
    tst = header(t["test_title"], [(p.rect(170, 30, GREY, object_id=oid("OBJ_TEST"), name="OBJ_TEST"), 302, 5),
                                   (string("STR_TEST", 170, 30, t["off"].ljust(10), F16x24, WHITE, C), 302, 5)])
    tst += [(p.text(200, 22, t["t_out"], DARK_GREEN, F12x16, L), 10, 44), (p.text(200, 22, t["t_in"], DARK_GREEN, F12x16, L), 260, 44)]
    for i in range(OUTPUTS):
        y = 70 + i * 37
        name = str(i + 1) if i < 8 else f"M{i - 7}"
        tst += [(p.text(40, 32, name, BLACK, F16x24, L), 10, y), (inp(f"IN_TEST{i + 1}", 96, 32, 100, 0, 200, 1.0, 0, off=-100), 54, y),
                (p.text(20, 32, "%", LABEL, F12x16, L), 154, y),
                (p.ellipse(22, 22, GREY, BLACK, 1, object_id=oid(f"LED_T{i + 1}"), name=f"LED_T{i + 1}"), 184, y + 5)]
    for i in range(ANALOGS):
        tst += [(p.text(70, 32, f"AIN{i}", BLACK, F12x16, L), 260, 70 + i * 37), (num(f"OUT_RAW{i}", 90, 32, 0, 1.0, 0, F16x24), 330, 70 + i * 37),
                (p.text(40, 32, "mV", LABEL, F12x16, L), 428, 70 + i * 37)]
    for i, d in enumerate(("WORK1", "BIN1", "BIN2")):
        y = 224 + i * 37
        tst += [(p.text(100, 32, d, BLACK, F12x16, L), 260, y),
                (p.ellipse(22, 22, GREY, BLACK, 1, object_id=oid(f"LED_D{i + 1}"), name=f"LED_D{i + 1}"), 398, y + 5)]
    for i in range(2):
        y = 336 + i * 37
        tst += [(p.text(70, 32, f"FLOW{i + 1}", BLACK, F12x16, L), 260, y), (num(f"OUT_FLOW{i + 1}", 90, 32, 0, 0.1, 1, F16x24), 330, y),
                (p.text(40, 32, "Hz", LABEL, F12x16, L), 428, y)]
    tst += [(p.text(464, 24, t["hint"], MAROON, F8x12, L), 10, 446)]
    # --- Bus data --------------------------------------------------------------------------
    bus = header(t["bus_title"])
    rows = [("GSPEED", t["gspeed"], "km/h", 0.1, 1), ("WSPEED", t["wspeed"], "km/h", 0.1, 1), ("MSPEED", t["mspeed"], "km/h", 0.1, 1),
            ("RPTO", t["rpto"], t["rpm"], 1.0, 0), ("FPTO", t["fpto"], t["rpm"], 1.0, 0), ("RHITCH", t["rhitch"], "%", 0.1, 1)]
    for i, (n, lab, unit, s, d) in enumerate(rows):
        y = 52 + i * 46
        bus += [(p.ellipse(22, 22, GREY, BLACK, 1, object_id=oid(f"LED_{n}"), name=f"LED_{n}"), 12, y + 5),
                (p.text(260, 32, lab, BLACK, F12x16, L), 44, y), (num(f"OUT_{n}", 110, 32, 0, s, d), 300, y), (p.text(60, 32, unit, LABEL, F12x16, L), 416, y)]
    bus += [(p.hline(456, DARK_GREEN, 2), 12, 336)]
    bus += row(346, t["used"], string("STR_SPEED_SRC", 170, 32, "-".ljust(10)))
    bus += row(388, t["tc"], string("STR_TC", 170, 32, "-".ljust(10)))
    bus += [(p.text(200, 32, t["revs"], BLACK, F12x16, L), 12, 430), (num("OUT_REVS2", 110, 32, 0, 0.01, 2), 300, 430)]
    # --- Geometry --------------------------------------------------------------------------
    geo = header(t["geo_title"])
    rows = [(t["rows"], inp("IN_ROWS", 110, 32, 6, 1, 48, 1.0, 0), ""), (t["spacing"], inp("IN_SPACING", 110, 32, 750, 100, 2000, 0.1, 1), "cm"),
            (t["width"], num("OUT_WIDTH", 110, 32, 4500, 0.001, 2, colour=BLUE), "m"), (t["conn"], lst("IN_CONN", 170, 32, 0, t["conns"]), ""),
            (t["x"], inp("IN_GEO_X", 110, 32, 1500, 0, 20000, 0.1, 1), "cm"),
            (t["y"], inp("IN_GEO_Y", 110, 32, -YOFF, 0, -2 * YOFF, 0.1, 1, off=YOFF), "cm"), (t["worksrc"], lst("IN_WORKSRC", 170, 32, 0, t["works"]), "")]
    for i, (a, o, u) in enumerate(rows):
        geo += row(50 + i * 44, a, o, u)
    geo += [(p.text(464, 24, t["geo_hint"], MAROON, F12x16, L), 12, 364)]
    # Top view: tractor, connection point and the toolbar
    geo += [(p.rect(60, 40, rgb(0, 3, 0), BLACK), 210, 392), (p.rect(4, 22, BLACK), 238, 432), (p.ellipse(10, 10, RED, BLACK), 235, 430),
            (p.rect(280, 10, rgb(4, 2, 0), BLACK), 100, 454), *[(p.rect(6, 12, BLACK), 116 + i * 48, 464) for i in range(6)]]
    # --- Alarms ----------------------------------------------------------------------------
    sign = [(p.polygon(120, 104, [(60, 0), (120, 104), (0, 104)], YELLOW, BLACK, 3), 180, 40), (p.text(40, 60, "!", BLACK, F32x48, C), 220, 76),
            (p.rect(460, 120, WHITE, BLACK, 2), 10, 230)]
    alarm = [*sign, (p.text(480, 40, t["alarm"], WHITE, F32x32, C), 0, 170),
             (string("STR_ALARM1", 440, 40, "AIN3".ljust(26), F16x24, BLACK, C), 20, 240),
             (string("STR_ALARM2", 440, 40, "".ljust(26), F16x24, RED, C), 20, 294)]
    no_speed = [*sign, (p.text(480, 40, t["no_speed"], WHITE, F24x32, C), 0, 170),
                (p.text(440, 40, t["no_speed_1"], BLACK, F16x24, C), 20, 240), (p.text(440, 40, t["no_speed_2"], BLACK, F16x24, C), 20, 294)]

    # --- Keys ------------------------------------------------------------------------------
    icons = dict(KEY_ONOFF=("I/O", t["on"]), KEY_CAL=("IN", t["cal"]), KEY_OUT=("OUT", t["out"]), KEY_TEST=("T", t["test"]),
                 KEY_BUS=("CAN", t["bus"]), KEY_GEO=("X/Y", t["geo"]), KEY_HOME=("<<", t["home"]), KEY_PREV=("<", t["prev"]),
                 KEY_NEXT=(">", t["next"]), KEY_ZERO=("0", t["zero"]), KEY_TEST_ONOFF=("I/O", t["on"]), KEY_ALL_OFF=("0", t["all_off"]),
                 KEY_DDOP=("TC", t["ddop"]), KEY_ACK=("OK", t["ack"]))
    for i, k in enumerate(KEY_NAMES):
        big, small = icons[k]
        KEYS[k] = (5000 + i, i + 1)
        p.key(5000 + i, i + 1, [(p.text(60, 36, big, BLACK, F16x24 if len(big) > 2 else F24x32, C), 0, 2),
                                (p.text(60, 18, small, BLACK, F6x8 if len(small) > 7 else F8x12, C), 0, 40)], name=k)
    kid = lambda *names: [KEYS[n][0] for n in names]  # noqa: E731
    p.soft_key_mask(2000, kid("KEY_ONOFF", "KEY_CAL", "KEY_OUT", "KEY_TEST", "KEY_BUS", "KEY_GEO"))
    p.soft_key_mask(2001, kid("KEY_HOME", "KEY_PREV", "KEY_NEXT", "KEY_ZERO"))
    p.soft_key_mask(2002, kid("KEY_HOME", "KEY_PREV", "KEY_NEXT"))
    p.soft_key_mask(2003, kid("KEY_HOME", "KEY_TEST_ONOFF", "KEY_ALL_OFF"))
    p.soft_key_mask(2004, kid("KEY_HOME"))
    p.soft_key_mask(2005, kid("KEY_HOME", "KEY_DDOP"))
    p.soft_key_mask(2100, kid("KEY_ACK"))
    for name, skm, items in (("DM_MAIN", 2000, m), ("DM_CAL", 2001, cal), ("DM_OUT", 2002, out), ("DM_TEST", 2003, tst),
                             ("DM_BUS", 2004, bus), ("DM_GEO", 2005, geo)):
        p.data_mask(MASKS[name], skm, items, name=name)
    p.alarm_mask(MASKS["AM_FAULT"], 2100, alarm, name="AM_FAULT")
    p.alarm_mask(MASKS["AM_SPEED"], 2100, no_speed, name="AM_SPEED")
    p.working_set(MASKS["DM_MAIN"], [(p.text(60, 30, "Strip", DARK_GREEN, F12x16, C), 0, 2), (p.text(60, 26, "till", DARK_GREEN, F12x16, C), 0, 30)])
    # the working set carries its language code at the end
    ws = p.objects[0]
    p.objects[0] = ws[:-2] + t["lang"].encode()
    return p


def main():
    pools = {}
    for t in (HU, EN):
        p = build(t)
        data = p.build()
        pools[t["lang"]] = (data, p.names)
        out = ROOT / "pool" / f"strip_till_{t['lang']}.iop"
        out.parent.mkdir(exist_ok=True)
        out.write_bytes(data)
        print(out.name, len(data), "bytes", len(p.objects), "objects")
    if pools["hu"][1] != pools["en"][1]:
        raise SystemExit("the two languages got different object ids")
    names = pools["hu"][1]
    lines = ["// Generated by tools/make_pool.py, do not edit", "#pragma once", "#include <cstdint>", "namespace pool", "{"]
    lines += [f"constexpr std::uint16_t {n} = {i};" for n, i in sorted(names.items(), key=lambda x: x[1])]
    lines += [f"constexpr std::uint8_t {n}_CODE = {c};" for n, (_, c) in KEYS.items()]
    lines += [f"constexpr std::uint8_t {n}_CODE = {c};" for n, c in BUTTONS.items()]
    lines += ["}", ""]
    (ROOT / "include" / "pool_ids.hpp").write_text("\n".join(lines))
    lines = ["// Generated by tools/make_pool.py, do not edit", "#pragma once", "#include <cstdint>", "namespace pool", "{"]
    for lang, (data, _) in pools.items():
        lines.append(f"alignas(4) constexpr std::uint8_t POOL_{lang.upper()}[] = {{")
        lines += ["\t" + ", ".join(f"0x{b:02X}" for b in data[i:i + 20]) + "," for i in range(0, len(data), 20)]
        lines.append("};")
    lines += ["}", ""]
    (ROOT / "include" / "pool_data.hpp").write_text("\n".join(lines))


if __name__ == "__main__":
    main()
