# Tank-empty calibration: findings and possible changes

Started 2026-12-17. Notes from tracking down a level reading that was too high, and the plan for checking calibration the next time the tank is empty.

## What happened

On 2026-12-17 the CrowPanel admin page showed the tank at **100%** with a distance of **25.6 cm**. A tape measurement from the sensor to the water line gave about **60 cm**, roughly 75% full. Condensation on the sensor face was ruled out, and nothing sat in the beam path.

### How the firmware works out the level

From [src/main.cpp](src/main.cpp) (`levelPercentFromDistance()`):

```
sensor-to-bottom = FULL_DEPTH_CM + gap = 134 + 27.5 = 161.5 cm
water depth      = sensor-to-bottom − measured distance
level %          = water depth / 134 × 100   (clamped 0–100)
```

| Distance | Water depth | Level |
|---|---|---|
| 25.6 cm (reported, before fix) | 135.9 cm | 101% → shown as 100% |
| 47.8 cm (reported, after fix) | 113.7 cm | 85% |
| 60 cm (tape) | 101.5 cm | 76% |

At 60 cm the formula gives 76%, which matches the ~75% estimate. **So the "Sensor face to full-water line" setting (gap, 27.5 cm) wasn't the problem. The distance reading was.** Setting the gap to match the bad reading would have needed about −7 cm, which the firmware rejects (it accepts 0–80 cm). It would also have been wrong once the sensor read correctly again.

### What the admin page history showed

- **Noisy, not stuck:** recent readings jumped between 22.6 and 37.2 cm from one 15-minute report to the next. Real water doesn't move like that. The pattern points to clutter echoes near the sensor (the riser or lid opening wall, a pipe, or transducer ringing) instead of the water surface. The JSN-SR04T beam is wide (roughly 45–70°), and `pulseIn()` takes the **first** echo it hears.
- **Read correctly on Dec 13:** the level chart sat around 78–82% (about 52–58 cm). On Dec 14, the 0.75" rain day, it jumped to about 100% and stayed there apart from dips.
- **Water in/out chart is wrong:** the ~400 gal "in" and "out" bars on Dec 13–15 are mostly the noisy readings being counted as flow. They should go back to normal once readings are stable.

### Fix applied

Turning the lid the sensor is mounted on moved the sensor away from whatever was echoing. The reading went to **47.8 cm** (85%). That's much more believable, but still about **12 cm short** of the 60 cm tape measurement (85% vs about 76%).

### Possible reasons for the remaining 12 cm

- **Different reference points:** the tape may have been measured from the lid top or opening rim instead of the transducer face. Check where the face sits compared with the lid.
- **A weaker stray echo:** the sensor may still pick up part of a wall or pipe at about 48 cm before it hears the water.
- **Speed of sound:** the firmware uses 343 m/s (20 °C). At 5–10 °C sound travels about 1–2% slower, which is about 1 cm at 60 cm. That's too small to explain 12 cm on its own.

## Plan for when the tank is empty

The goal is two reliable points (today's partial-fill point and an empty-tank point) to tell an **offset** error from a **scale** error.

### What to record

1. Date and time, and the outdoor air temperature.
2. Lid and sensor position (mark the lid so it can go back to the same position).
3. **Tape measurement from the transducer face to the tank bottom.** Measure from the face itself, not the lid.
4. **Tape measurement from the transducer face to the full-water line** (overflow outlet bottom). This checks the gap directly.
5. **Tank depth from the bottom to the full-water line.** This checks `FULL_DEPTH_CM` (134 cm / 53 in).
6. **Reported distance for at least 3–4 reports in a row** (or BOOT-button wakes). Note how much the readings vary.
7. If you can, also record a tape measurement and reported distance at one level in between as the tank drains or refills.

### What to compare

| Check | Expected (current settings) | If it's different |
|---|---|---|
| Tape: face → bottom | 161.5 cm (134 + 27.5) | Fix the gap and/or `FULL_DEPTH_CM` |
| Tape: face → full line | 27.5 cm | Change "Sensor face to full-water line" on the admin page |
| Tape: bottom → full line | 134 cm | Change `FULL_DEPTH_CM` in [src/main.cpp](src/main.cpp) (needs a firmware update) |
| Reported vs tape distance (empty) | Equal | See below |

### How to read the result

- **Readings off by the same number of cm at both points (offset):** the sensor is reporting from a different reference point than the tape. Change the gap to fit (the admin page setting, no firmware change needed).
- **Readings off by a percentage that grows with distance (scale):** change `SOUND_CM_PER_US` in [src/main.cpp](src/main.cpp) (currently `0.0343`). Use (current value × tape distance ÷ reported distance).
- **Empty reading is correct but partial readings are short:** the sensor is still catching a stray echo partway down. Fix the mounting (move or angle it away from walls and pipes, make sure the probe extends below any riser or collar) instead of changing settings.
- **Readings jump around by more than a few cm between reports:** go back to the mounting first, or add the diagnostic logging below.

## Possible firmware changes (not made yet)

- **Log the raw pings:** add the min and max of the 5 pings to the serial output and the ESP-NOW payload, to show whether a wake gets a clean echo or a scattered one. This fits easily in 250 bytes, and it also needs the CrowPanel's `processPacket()` updated so the CrowPanel can show the new values.
- **Raise `BLIND_ZONE_CM` from 20 to about 30:** this drops very close stray echoes, but the full-water line is only 27.5 cm from the face, so real readings at or near full would be dropped too. The "no echo near full" rule would then report them as full. Only worth doing if close false echoes come back.
- **Correct speed of sound for temperature:** only if the empty-tank check shows a scale error and a temperature sensor gets added. Probably not worth it for a 1–2% effect.
- **Smooth the water in/out totals on the CrowPanel side:** ignore changes smaller than the sensor's noise so jumpy readings don't show up as fake flow.
