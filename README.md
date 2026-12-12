# PH-TAIK Firmware Prototype
**PharmaHub Thermo-Adaptive Insulin Kinetics**: a temperature-aware insulin pump control core.

> ## ⚠️ Research prototype: not for human use
> This code has **not** been validated as medical device software. It must **never** be flashed onto, or connected to, an insulin pump worn by a person. Insulin dosing errors can cause severe hypoglycaemia, diabetic ketoacidosis or death.
> A real device needs development under IEC 62304, ISO 14971 and IEC 60601-2-24, clinical studies, and approval from NAFDAC and other regulators.

## What it does
Every minute, the control core:
1. Checks two reservoir thermistors against each other and detects sensor faults.
2. Tracks insulin potency with a first-order **Arrhenius** heat-damage model, and raises a "replace reservoir" alarm below 90%.
3. Runs subcutaneous absorption on a **thermal clock** (Q10 skin-temperature law) and counts insulin on board in thermal time.
4. Computes a **Delivery Confidence Score** and switches between `NORMAL` (self-regulating), `CAUTION` (extended bolus and beep) and `HOLD` (delay, beep, ask the user to confirm).
5. Delivers insulin at a **zero-order** rate, with predictive low-glucose suspend, a basal cap, a maximum delivery rate and no automatic late boluses.

The full design, the equations and the simulation results are in the PH-TAIK design doc.

## Repository layout
| Path | Contents |
|---|---|
| `src/ph_taik.h`, `src/ph_taik.c` | Portable C99 control core: no heap, no OS, one `pht_step()` call per minute |
| `hal/hal.h` | Hardware abstraction layer to implement for a target board (sensors, motor, buzzer, screen) |
| `hal/main_target.c` | Example main loop for a microcontroller |
| `sim/virtual_patient.c` | Virtual-patient test bench (Hovorka absorption + Bergman minimal model), 24 h with heat and sensor-fault events |
| `tests/test_ph_taik.c` | 23 safety unit tests |
| `.github/workflows/ci.yml` | Builds and runs the tests on every push |

## Build and test
Needs `gcc` and `make` (Linux, macOS, or Windows with WSL or MSYS2).
```bash
make test   # run the safety unit tests
make sim    # run the virtual patient, CSV results go to build/
```

Expected virtual-patient result:
`TIR 75.3%  <70 0.0%  >180 24.7%  min 89  max 294  mean 149  insulin 35.4 U`

## Known limitations / TODO
- All parameters are illustrative. Measure Q10 and the Arrhenius constants for the real insulin and pump.
- Test against a validated virtual population (e.g. the UVA/Padova simulator) with CGM noise and delay.
- If the bolus queue is full, a new bolus is not queued. This must raise an alarm in a real device.
- Add an independent safety processor, watchdog, persistent logs and a fault-tree analysis.
- Floating-point math assumes an MCU with an FPU (e.g. Arm Cortex-M4F).

## Licence
No licence has been chosen yet. Until one is added, all rights are reserved by PharmaHub.
