# PharmaHub PH-TAIK insulin pump algorithm

Dec 11, 2026 · @AUGUSTINE

## Important: research concept only

This document describes an in-silico (computer-simulated) design concept. It is **not** a validated medical device algorithm and must not be used to dose insulin in any person. Insulin is a high-alert medicine: a dosing error can cause severe hypoglycaemia, diabetic ketoacidosis or death.

Turning this into a real pump would need engineering under IEC 62304 (medical device software), ISO 14971 (risk management) and IEC 60601-2-24 (infusion pumps), then clinical trials and approval from NAFDAC and other regulators. All parameter values are illustrative textbook-range values for one virtual 70 kg adult with type 1 diabetes.

## Summary

PH-TAIK (PharmaHub Thermo-Adaptive Insulin Kinetics) is a pump control concept that treats temperature as a main input. It does three things standard pumps don't:

- **Heat-damage memory.** It tracks how much the insulin in the reservoir has been damaged by heat over time, using a first-order Arrhenius decay model, and alarms when estimated potency drops below 90%.
- **Thermal clock.** A warm infusion site absorbs insulin faster, so the algorithm slows boluses down and counts insulin on board in thermal time rather than clock time.
- **Delivery Confidence Score.** A score from 0 to 1 switches the pump between NORMAL (self-regulating), CAUTION (deliver slowly and beep) and HOLD (delay boluses, beep, alarm).

In a 24-hour simulation with a hot afternoon, a temperature-sensor fault and a hot bath, PH-TAIK kept 75.2% time in range against 77.4% for a standard pump, with no lows for either and the same mean glucose (about 150 mg/dL). When the insulin had already been heat-damaged to 60% potency, the standard pump fell to 56.4% time in range, while PH-TAIK detected the damage, asked for a new reservoir and kept 75.2%.

The honest takeaway: the safety layer costs a little glucose control on a normal day and pays off when the insulin or the sensors are actually compromised. The first two versions of the algorithm were too cautious and did worse than a standard pump; the results section explains what changed.

## The kinetic model

The model has five layers. Units: insulin in mU (milliunits), time in minutes, glucose in mg/dL.

**1. Delivery (zero-order).** The pump delivers at a constant rate that doesn't depend on how much insulin is already in the body.

- u(t) = u\_basal(t) + u\_bolus(t)
- Basal: the programmed rate (1 U/h = 16.7 mU/min), adjusted by the controller.
- Boluses: short constant-rate pulses, or square-wave (extended) pulses when the site is warm.

**2. Formulation stability (first-order, Arrhenius).** Active insulin potency P falls in proportion to itself, faster when the reservoir is hot.

- dP/dt = −k\_deg(T\_res) · P
- k\_deg(T) = k\_ref · exp\[−(Ea/R) · (1/T − 1/T\_ref)\], with T in kelvin, T\_ref = 25 °C, Ea = 90 kJ/mol and k\_ref ≈ 2% potency loss per month at 25 °C (both illustrative)
- Insulin that actually reaches the body: u\_eff = u · P

**3. Subcutaneous absorption (first-order chain on a thermal clock).** Two first-order compartments (Hovorka model) whose time constant shortens as the site warms.

- dS1/dt = u\_eff − S1/t′
- dS2/dt = (S1 − S2)/t′
- t′ = t\_max / φ(T\_skin), with t\_max = 55 min
- φ(T\_skin) = Q10^((T\_skin − 33)/10), with Q10 = 2 (absorption about doubles for every 10 °C of site warming)

**4. Plasma pharmacokinetics (first-order elimination).**

- dI/dt = S2/(t′ · V\_I · BW) − k\_e · I, with V\_I = 0.12 L/kg and k\_e = 0.138 /min
- At a steady basal rate this gives I\_b = u/(V\_I · BW · k\_e) ≈ 14 mU/L.

**5. Pharmacodynamics (Bergman minimal model plus meal absorption).**

- dX/dt = −p2 · X + p3 · (I − I\_b) (insulin action; p2 = 0.025 /min, insulin sensitivity p3/p2 = 5.2 × 10⁻⁴)
- dG/dt = −(p1 + X) · G + p1 · G\_b + Ra(t)/V\_G (p1 = 0.01 /min, V\_G = 1.6 dL/kg)
- Ra(t): carbohydrate absorbed through two first-order gut compartments (time constant 40 min, 80% bioavailable).

## What's new in PH-TAIK

Each building block above is established science. What PH-TAIK adds is how they are combined and used for control. As far as I know these exact formulations haven't been published, but I can't guarantee that, and none of them has been tested in people.

**1. Thermal-clock insulin on board.** Instead of counting insulin on board (IOB) in clock minutes, the algorithm counts it in thermal time:

- τ(t) = ∫ φ(T\_skin(s)) ds
- IOB(t) = Σ D\_i · A(τ(t) − τ\_i), where A(x) = e^(−x/t\_max) · (1 + x/t\_max + (x/t\_max)²/2) is the fraction of dose D\_i still active after a three-stage first-order chain
- An hour at a 39 °C site counts as about 1.5 reference hours, so insulin given on a hot day is treated as used up sooner. This lowers the risk of stacking correction doses.

**2. Heat-damage memory.** The pump integrates the Arrhenius equation over its own reservoir temperature log, so it always has an estimate of the potency of the insulin it is delivering. It compensates small losses (up to 1/0.9, about 11% more insulin) and alarms "replace reservoir" below 90% potency.

**3. Delivery Confidence Score (DCS).**

- DCS = min(1, 0.95 · P/0.90 + 0.05) × S\_valid × h(T\_res) × g(T\_skin)
- S\_valid = 1 if two independent reservoir thermistors agree within 1.5 °C and read a plausible value, otherwise 0
- h(T\_res) = 1 at or below 30 °C, 0.9 between 30 and 42 °C, and 0.5 at or above 42 °C or at or below 2 °C (freezing)
- g(T\_skin) = 1 at or below 37 °C, otherwise 0.9
- States: NORMAL if DCS ≥ 0.95, CAUTION from 0.75 to 0.95, HOLD below 0.75

**4. Thermally matched bolus shaping.** When the site is warm, a bolus is spread over 20·φ minutes (or 45 minutes in CAUTION) instead of given all at once, so faster absorption doesn't create a sharp insulin peak.

## The control algorithm

The loop runs every minute.

1. **Read the inputs:** CGM glucose, two reservoir thermistors, skin temperature at the infusion site, and clock time.
2. **Check the sensors:** if the thermistors disagree by more than 1.5 °C or read outside 0–50 °C, mark the temperature as invalid.
3. **Update the models:** integrate potency P (Arrhenius), the thermal-clock speed φ and thermal time τ.
4. **Compute the DCS and choose the state** (NORMAL, CAUTION or HOLD). If P is below 90%, sound the "replace reservoir" alarm.
5. **Predict glucose 30 minutes ahead** with the PD model. If predicted glucose is below 80 mg/dL or current glucose is below 75 mg/dL, suspend basal (predictive low-glucose suspend). This applies in every state.
6. **Set the basal rate.** In NORMAL (self-regulating): programmed basal × clip(1 + (G\_pred − 110)/150, 0, 2), divided by potency (capped at 1/0.9). In CAUTION or HOLD: never above the programmed basal, and slowed by 1/φ when the site is hot. Temperature alone never stops basal completely, because stopping all insulin risks diabetic ketoacidosis.
7. **Handle bolus requests.** Bolus = carbs/ICR + (G − target)/ISF − thermal IOB. In NORMAL, deliver it now, extended over 20·φ minutes if the site is warm. In CAUTION, deliver it now as a 45-minute square wave and beep once. In HOLD, delay it and beep every minute for up to 30 minutes; if the temperature returns to normal, deliver it, otherwise ask the user to confirm on screen and deliver 80% over 60 minutes, because some of the meal has already been absorbed. A late bolus is never delivered automatically.
8. **Enforce hard limits:** maximum delivery rate 1.5 U/min, and no bolus at a reservoir temperature of 42 °C or more, or 2 °C or less, without user confirmation.
9. **Log everything** (temperatures, DCS, state, doses, alarms) for clinician review.

## Pump hardware design

- **Two independent reservoir thermistors.** With two, a single faulty sensor is detected instead of trusted.
- **Skin-contact temperature sensor** at the infusion set, to drive the thermal clock.
- **Insulated reservoir housing** with a reflective outer shell to slow heating in the sun. A phase-change material that melts around 28–30 °C can buffer short heat spikes.
- **Buzzer, vibration motor and screen** for three alarm levels (CAUTION, HOLD, replace insulin), plus phone notifications over Bluetooth.
- **Occlusion and air-in-line detection**, as in current pumps.
- **Real-time clock with a backup battery**, so the time-based logic and logs survive a battery change.
- **Independent safety processor** that enforces the hard limits even if the main controller fails, a standard safety architecture for infusion pumps.
- **Tubing and reservoir made of materials with low uptake of phenol and m-cresol** (see the logP section).

## Simulation results

The virtual day has meals of 50 g (07:00), 70 g (13:00) and 60 g (19:00). A hot afternoon (12:30–15:00) warms both the infusion site and the reservoir to 39 °C. One reservoir thermistor fails from 18:40 to 20:00, during dinner. A hot bath (22:00–22:45) warms the site to 40 °C.

| Metric | Standard pump | PH-TAIK v1 | PH-TAIK v2 | PH-TAIK v3 (final) |
| --- | --- | --- | --- | --- |
| Time in range, 70–180 mg/dL | 77.4% | 62.5% | 71.8% | 75.2% |
| Time below 70 mg/dL | 0% | 0% | 0% | 0% |
| Time above 180 mg/dL | 22.6% | 37.5% | 28.2% | 24.8% |
| Lowest glucose (mg/dL) | 106 | 99 | 91 | 89 |
| Highest glucose (mg/dL) | 252 | 326 | 297 | 294 |
| Mean glucose (mg/dL) | 150 | 173 | 154 | 150 |
| Total insulin (U) | 34.5 | 32.0 | 34.8 | 35.4 |

Version 1 was run before the hot-bath event was added, so its standard-pump comparison differed slightly (lowest glucose 114 mg/dL instead of 106).

**What changed between versions:**

- **v1** delayed boluses whenever the reservoir passed 37 °C and cancelled them after 30 minutes. Lunch and dinner insulin were lost, so glucose ran high.
- **v2** delivered boluses slowly in CAUTION and asked the user to confirm a reduced bolus after a 30-minute hold.
- **v3** judges the insulin by its accumulated heat damage instead of the instantaneous temperature, so a short hot spell only triggers CAUTION. The remaining gap to the standard pump comes from the dinner bolus held during the sensor fault.

**Stress test: insulin already heat-damaged to 60% potency** (for example, a pump left in a hot car):

| Metric | Standard pump | PH-TAIK v3 |
| --- | --- | --- |
| Time in range | 56.4% | 75.2% |
| Time above 180 mg/dL | 43.6% | 24.8% |
| Mean glucose (mg/dL) | 188 | 150 |

This assumes the pump was logging temperature while the damage happened, and that the user replaced the reservoir within 30 minutes of the alarm. Insulin damaged before it was loaded into the pump would not be detected.

The full chart (glucose, delivery, temperatures and pump states over the day) and the Python simulation code were sent alongside this doc.

## logP and logD check

logP (how a neutral molecule splits between octanol and water) and logD (the same at a given pH, counting charged forms) are designed for small drug molecules. They aren't meaningful design parameters for insulin itself, so I haven't made up values for it.

- **Insulin** is a 51-amino-acid peptide hormone (about 5.8 kDa) and very water-soluble. How fast it is absorbed from under the skin depends on hexamers breaking down into monomers and on blood flow at the site, not on lipophilicity. Its isoelectric point is around 5.3–5.4, so it carries a net negative charge in neutral (pH 7.4) formulations, which keeps it dissolved.
- **Where logP does matter: the preservatives.** Pump insulins contain phenol (logP about 1.5) and m-cresol (logP about 2.0). These are lipophilic enough to be absorbed into some plastics, and losing preservative can let insulin aggregate in the tubing. Both are almost entirely un-ionised at pH 7.4, so their logD there is about the same as their logP. That is why the design calls for tubing and reservoir materials with low phenol and m-cresol uptake, and why the model's 2%-per-month stability figure should be replaced with real stability data for the actual insulin, pump and tubing.
- **Heat** speeds up both chemical breakdown and aggregation (fibrillation) of insulin. The Arrhenius term models the first; aggregation would need its own model in a real device.

## Limitations and next steps

- **One virtual patient, one day.** The design needs testing on a validated virtual population, such as the UVA/Padova type 1 diabetes simulator, across many days and conditions (exercise, illness, sensor noise).
- **Illustrative parameters.** The Q10 value for skin temperature and the Arrhenius constants need real measurements for the specific insulin and pump.
- **Perfect glucose readings.** The simulation has no CGM delay or noise.
- **A basic controller.** Commercial automated insulin delivery systems use model-predictive control backed by extensive safety work. PH-TAIK's temperature layer is meant to sit on top of such a controller, not replace it.
- **Path to a real device:** bench testing of the temperature sensing and insulin stability, then simulator validation, human-factors testing of the alarms, a clinical study with ethics approval, and a regulatory submission (NAFDAC, plus FDA or CE marking for export).
