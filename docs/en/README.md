# Strip-till controller – operating manual

*[Magyar](../hu/README.md) · [Back to the project](../../README_en.md)*

The controller holds the pressure of three cylinder circuits on the row units at the values you set. Its screens appear on the tractor's ISOBUS terminal, so it needs no display of its own.

> ⚠️ **In development.** It is tested with a simulated machine and has not run on a real one yet. It has no emergency stop: there must always be a separate way to shut off the hydraulics and the air. Switch the control off and release the pressure before working on the machine.

**Contents:** [The three circuits](#the-three-circuits) · [Main screen](#main-screen) · [In the field](#in-the-field) · [Faults](#faults) · [Inputs](#inputs-the-pressure-sensors) · [Outputs](#outputs-the-valves) · [Test](#test) · [Bus data](#bus-data) · [Geometry](#geometry) · [First start](#first-start) · [Troubleshooting](#troubleshooting)

## The three circuits

| Circuit | Cylinder | Where | Default target | Valve output | Pressure sensor |
|---|---|---|---|---|---|
| **1 Carriage** | hydraulic | front top, at the linkage | 60 bar | 9 (M1) | AIN0 |
| **2 Row cleaner** | hydraulic | above the row cleaner disc | 60 bar | 10 (M2) | AIN1 |
| **3 Closer** | air | between the side disc and the press wheel | 4 bar | 1 | AIN2 |

AIN3 measures the supply pressure. All defaults can be changed on the screens.

## Main screen

![Main screen at work](screen_1000.png)

### The row of a circuit

| Item | Meaning |
|---|---|
| Coloured dot | state of the circuit, see below |
| % | how hard the controller drives the valve. Negative: in the other direction |
| **TARGET** | the pressure you want. Change it with **−** and **+**, hold one to keep changing it. Tap the number to enter an exact value |
| **ACTUAL** | the pressure measured by the sensor |

One press is 1 bar, or 0.1 bar if the circuit's sensor measures up to 50 bar. By default that is the Closer.

### Colours

The dot in the row and the cylinder in the drawing always have the same colour.

| Colour | Meaning |
|---|---|
| ⚪ grey | the control is off |
| 🟢 green | the pressure is at the target |
| 🟠 orange | the pressure has not reached the target yet, or has moved away from it |
| 🔴 red | fault at the circuit's sensor: no signal, or the pressure is outside the set limits |

| Switched off | Supply pressure too low |
|---|---|
| ![Switched off](main_off.png) | ![Fault, the circuits are orange](main_fault.png) |

### Lower part

| Item | Meaning |
|---|---|
| Supply | the supply pressure |
| Speed, PTO | sent by the tractor on the ISOBUS |
| Revs/m² | PTO revolutions per square metre |
| Work state | YES when the control is on, and the machine is working and moving. Set where this comes from on the [Geometry](#geometry) page |
| Area | area worked since power-up, with the control on. It is lost when the power goes off |

### Keys

| Key | What it does |
|---|---|
| **I/O** ON/OFF | switches the pressure control on and off |
| **IN** Inputs | sensor calibration, fault limits |
| **OUT** Outputs | valve settings |
| **T** Test | drives outputs by hand, shows the inputs live |
| **CAN** Bus data | what the tractor sends |
| **X/Y** Geometry | rows, row spacing, dimensions |

On the other pages the **<<** Back key returns here.

## In the field

1. Start the tractor and supply the machine with pressure. After power-up the control is **always OFF**.
2. Check the TARGET values and change them with − and + if needed.
3. Press **I/O**. The title bar shows **ON**, and the circuits turn from orange to green as they reach their target.
4. The targets can be changed while driving, the controller follows at once.
5. Switch off with **I/O** when you finish. All outputs go off. Whether pressure stays in the cylinder depends on the valve.

Settings are saved 2 seconds after a change. Wait that long before you cut the power.

If the connection to the terminal is lost, the control switches itself off, because nobody could see or stop it. Switch it on again once the terminal is back.

The tractor's **Stop all implement operations** button also switches the control and the output test off. The title bar shows **STOP** as long as it is pressed. The output test also ends when the terminal shows another machine. After it is released, switch the control on again with **I/O**.

## Faults

![Fault](screen_1100.png)

The upper line names the input and the circuit, the lower one shows the measured and the allowed value.

| Fault | What the controller does |
|---|---|
| **No sensor signal** | switches the circuit's output off, it never controls without a measurement |
| **Pressure too high** (`>`) | backs off: releases a proportional valve, drives the others towards less pressure |
| **Pressure too low** (`<`) | only warns, the control goes on. Only watched while the control is on |

**OK** ACK returns to the previous page. FAULT stays in the title bar as long as the cause is there. If the fault goes away and comes back, it warns again.

The pressure limits are off by default. Tick them on the [Inputs](#inputs-the-pressure-sensors) page.

### No speed signal

![No speed signal](screen_1101.png)

Appears when the tractor's speed signal is lost while the control is on. The pressure control keeps running, but the area and Revs/m² do not count until the signal is back. **OK** ACK closes it, and it also goes away by itself when the signal returns. It warns again at the next loss.

It does not appear if there has been no speed signal since the controller started, for example in a workshop without a tractor.

## Inputs: the pressure sensors

![Inputs](screen_1001.png)

**<** and **>** step through AIN0, AIN1, AIN2 and AIN3 (supply).

| Setting | Meaning |
|---|---|
| Measured signal | the sensor's signal now, in millivolts |
| Pressure | the pressure calculated from it |
| Zero point (offset) | the signal at 0 bar |
| Divisor | mV per bar |
| 0.1 bar display | ticked: one decimal, otherwise whole bars |
| Fault below / Fault above | the two pressure limits, each can be switched on separately |
| Fault delay | how long the fault must last before it warns |

**The divisor** is the signal range divided by the range of the sensor. A 0.5–4.5 V sensor has a signal range of 4000 mV:

| Sensor | Divisor |
|---|---|
| 0–250 bar | 4000 / 250 = **16.0** |
| 0–10 bar | 4000 / 10 = **400.0** |

**Set zero:** with no pressure in the system, press **0** Set zero to take the present signal as the zero point. Never use it under pressure, it would shift every reading.

## Outputs: the valves

![Outputs](screen_1002.png)

**<** and **>** step through the three circuits.

| Setting | Meaning |
|---|---|
| Valve type | see the next table |
| Output number | 1–8: section outputs, 9: M1, 10: M2. Give every circuit its own output |
| Pressure input (AIN) | the sensor that measures this circuit |
| Gain (Kp) | how strongly it reacts to an error |
| Integral (Ki) | how fast it removes the remaining error |
| Deadband | an error this small is left alone |
| PWM minimum | the valve is never driven with less than this (where it starts to move) |
| PWM maximum | the strongest signal |
| Pulse | how many % of a 100 ms window the valve is open |
| Pause after it | the wait before the next pulse |

| Valve type | For | Settings that matter |
|---|---|---|
| **Prop. PWM** | proportional pressure valve | Kp, Ki, deadband, PWM minimum and maximum |
| **Two-way** | separate directions for more and less pressure | Kp, Ki, deadband, PWM minimum and maximum |
| **Timed** | on/off valve, usually for air | deadband, PWM maximum, pulse, pause |

**If the pressure swings around the target,** lower Kp and Ki, or raise the deadband. With a timed valve use a shorter pulse or a longer pause. **If it reaches the target too slowly,** do the opposite. Change one value at a time.

## Test

![Test](screen_1003.png)

Drives the outputs one by one and shows every input live.

> ⚠️ In the test the cylinders can move regardless of the pressure. Keep everybody away from the machine.

1. Stop, and switch the control off on the main screen. The test does not start otherwise.
2. Press **I/O**, the title bar shows TEST.
3. Enter a value from −100 to +100 % for an output. Negative is the other direction.
4. **0** All 0 switches every output off.

The test ends when the machine moves, after 60 seconds without a change, or when you leave the page.

On the right, AIN0–AIN3 are the raw sensor signals, WORK1, BIN1 and BIN2 the switch inputs (green: active), FLOW1 and FLOW2 the frequencies of the pulse inputs.

## Bus data

![Bus data](screen_1004.png)

Shows what the tractor sends. **Green:** fresh data arrives. **Grey:** none, the value is then 0.

- **Speed in use:** the speed selected by the tractor. Without it the radar/GPS speed, and then the wheel speed.
- **PTO:** the rear one counts, or the front one if there is no rear PTO message.
- **Task Controller:** OK when the terminal's task controller is connected.

The pressure control works without the tractor's data. Area, Revs/m² and work state do not.

## Geometry

![Geometry](screen_1005.png)

| Setting | Meaning |
|---|---|
| Number of rows, Row spacing | the working width is calculated from these |
| Connection | how the machine is attached to the tractor |
| Back from connection | distance from the connection point to the tools |
| Sideways (right +) | sideways offset, positive to the right |
| Work state source | **Always:** working whenever it moves. **WORK1 switch:** a switch on the machine. **Rear hitch:** the signal of the tractor's rear hitch |

The Task Controller and the area counter get the new dimensions when you leave the page, or at once with **TC** To TC. While the control is on they wait until it is switched off.

The Task Controller sees the target and actual pressure of the circuits, the area and the PTO data. It can also set the target pressures, for example from a prescription map.

## First start

1. **Without the valves:** connect the board and the sensors, and check that the main screen appears.
2. **Inputs:** set the divisor of all four sensors, then zero them with no pressure in the system.
3. **Outputs:** set the valve type, the output and the sensor of every circuit.
4. **Test:** check the outputs with a multimeter, and only then connect the valves.
5. **Test, at low pressure:** check for every circuit that the right cylinder moves and that a positive value raises the pressure. With two-way and timed valves a negative value must lower it.
6. **Inputs:** switch the fault limits on. The upper one must be below the pressure allowed for the cylinder and the hoses.
7. **Geometry:** enter the dimensions.
8. **Main screen:** switch the control on with low targets, and raise them step by step.

## Troubleshooting

| What you see | What to check |
|---|---|
| the machine does not appear on the terminal | power, ISOBUS connector. Wait half a minute, then restart the terminal |
| the control does not switch on | is the test still running, is the title bar showing STOP |
| it is on, but stays orange | is there enough supply pressure, are the output and sensor numbers right |
| the pressure moves away from the target | are the two wires of the valve swapped |
| it shows some pressure at 0 bar | zero the sensor with no pressure in the system |
| the test does not start | is the machine standing, is the control off |
| speed or PTO is 0 | is it grey on the Bus data page. If so, the tractor does not send it |
| the area does not grow | is the control on, is the machine moving, is the work state source right |

## Try it without a machine

The controller also runs on Windows with simulated hydraulics and the same screens. See [ISOBUS at home](https://gunicsba.github.io/ISOBUS/otthoni_proba_en.html).
