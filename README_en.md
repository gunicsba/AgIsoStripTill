# AgIsoStripTill – an ISOBUS ECU skeleton for strip-till

*[Magyar](README_hu.md)*

> ⚠️ **A starting point, not a finished product.** It is tested end to end on a PC with a simulated machine. The board firmware compiles, but it **has not run on a real board or machine yet**. It is not AEF certified and has no emergency stop. Only connect it to real cylinders if you can shut the hydraulics off separately.

**[Operating manual with pictures](docs/en/README.md):** what every screen and key does, first start, troubleshooting.

| Main screen | Calibration | Test |
|---|---|---|
| ![](docs/en/screen_1000.png) | ![](docs/en/screen_1001.png) | ![](docs/en/screen_1003.png) |
| **Output** | **Tractor messages** | **Geometry** |
| ![](docs/en/screen_1002.png) | ![](docs/en/screen_1004.png) | ![](docs/en/screen_1005.png) |

## What it does

- **3 pressure circuits with TARGET and ACTUAL.** They are called Carriage, Row cleaner and Closer; change the names in `tools/make_pool.py`, `app.cpp` and `ddop.cpp`.
- **TARGET on the main screen with − / + buttons**, hold one to keep changing it. One step is 1 bar, or 0.1 bar with a sensor of up to 50 bar. Tap the number to enter an exact value.
- **Input calibration** for all 4 analog inputs: `bar = (mV − zero point) / divisor`. *Set zero* takes the present signal as zero. Values are shown in 0.1 or 1 bar steps.
- **Low and high fault limits**, each with its own checkbox, and a delay. AIN3 is the supply pressure. The low limit only counts while the control is on. Above the high limit the circuit backs off.
- **Test page:** every output can be set from −100 to +100 %, next to all inputs live. It only starts at standstill with the control off, and stops after 60 seconds without a change.
- **Tractor messages:** radar/GPS, wheel and selected speed, front and rear PTO, rear hitch.
- **PTO revolutions per m²:** `rpm / (speed × working width)`, also sent to the Task Controller.
- **Geometry:** rows, row spacing, connection, offsets. The DDOP is built from it, and is sent again after a change.

### Valve types

| Mode | For | What it does |
|---|---|---|
| Prop. PWM | proportional pressure valve | moves the PWM until the pressure is right, then holds it |
| Two-way | up/down valve | drives in the direction of the error, 0 inside the deadband |
| Timed | on/off air valve | opens for a set % of 100 ms, then waits for the set time |

The idea comes from the `PIDmotor`, `PIDvalve` and `TimedCombo` modes of AOG_RC; the code is new.

### Task Controller (DDOP)

| Data | DDI |
|---|---|
| Target and actual pressure per circuit | 365, 366 (Downforce Pressure) |
| PTO speed | 390 |
| PTO revolutions per m² | 12 |
| Work state, area, working width | 141, 116, 67 |

There is no DDI for revolutions per area, so the general "count per area" is used. The TC can also set the target pressure.

## Try it on a PC, without hardware

You need the [Proemion hub](https://github.com/gunicsba/AgIsoStack-plus-plus/tree/gunicsba/proemion-hub/tools/proemion_hub) and AgIsoVirtualTerminal. Step by step: [gunicsba.github.io/ISOBUS/otthoni_proba_en.html](https://gunicsba.github.io/ISOBUS/otthoni_proba_en.html)

```
StripTill --lang en     the virtual implement, port 30002
StripTill --tractor     a virtual tractor: speed, PTO, hitch, port 30003
```

The hub's ports 30000–30004 are all one bus. We use one per program: 30000 VT, 30001 TC, 30002 implement, 30003 tractor. Change it with `--interface 127.0.0.1:<port>`.

The tractor window takes single keys, each press is a random step: `S`/`s` speed up/down 0.2–0.4 km/h, `P`/`p` PTO up/down 200–400 rpm, `H`/`h` hitch up/down 5–15 %, `0` stop, `X`/`x` speed signal off/on. The implement takes commands, with Enter: `supply 50` (bar), `ain 0 1500` (mV, −1 = back to the simulation), `sensor 0 0` (sensor fault), `din 0 1`, `flow 0 42`.

Build: `cmake -S . -B build && cmake --build build`. Test: `build/CoreTests`, and for the whole chain `python tests/end_to_end.py build <proemion_hub.py> out en`.

## Board: ESP32S3 RCv1.7

Pinout: [AgOpenShop ESP32 Rate board](https://claude.ai/artifact/KNkvet8QCzuHFW9gzfkVGT). Outputs 1–8 are the section outputs, 9 and 10 are M1 (MOT9) and M2 (ZONE1).

```sh
cd esp32/components/agisostack
git clone https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git upstream
git -C upstream checkout 7518c62
cd ../agiso_implement
git clone https://github.com/gunicsba/AgIsoImplementBase.git upstream
git -C upstream checkout 47e87c5
cd ../.. && idf.py build flash monitor     # ESP-IDF 5.3
```

For English screens add `-DCMAKE_CXX_FLAGS=-DSTRIPTILL_ENGLISH`.

- ⚠️ **On a brand new board** the flash voltage must first be burned to 3.3 V, once and for good (eFuse), or it does not start. Ask whether yours has been done. The tool is `RCV17_ELSO_FELTOLTES.zip` in the [Isobus_Esp_Sprayer](https://github.com/davidbalogh92/Isobus_Esp_Sprayer) release.
- Connect valves only after checking the outputs with a multimeter on the test page.
- Leave the board's 120 Ω terminator (jumper H3) open on an ISOBUS harness.
- Manufacturer code 1407 belongs to the AgIsoStack++ examples. It is fine for testing; a machine for sale needs its own.

## Changing the screens, and pictures for the documentation

The screens are in `tools/make_pool.py`, in Hungarian and English. Look at the result with `vt-render`; it needs no CAN bus and no terminal. The Windows `vt-render-<version>-Windows.exe` is among the [AgIsoVirtualTerminal releases](https://github.com/Open-Agriculture/AgIsoVirtualTerminal/releases).

```
python tools/make_pool.py
vt-render --pool pool/strip_till_en.iop --out docs/en
```

`end_to_end.py` also saves the screens as they look while it runs (`live_*.iop`). The pictures of the manual are drawn from these, with live values: `python tools/render_docs.py <vt-render> out docs/en`.

## Layout

| Place | Contents |
|---|---|
| `src/core` | measuring, valves, faults, test; no ISOBUS and no ESP32 |
| `src/app` | the machine on [AgIsoImplementBase](https://github.com/gunicsba/AgIsoImplementBase): screens, its own TC values, PTO and hitch. The base does the address, diagnostics, connections, area and the safe state |
| `src/pc` | PC program and the simulated machine |
| `esp32` | firmware for the RCv1.7 board |
| `tools`, `pool`, `include` | screen generator and its output |

## License

MIT, see [LICENSE](LICENSE).
