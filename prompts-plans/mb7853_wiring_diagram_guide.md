MB7389_wiring_diagram

Here is how the **MaxBotix MB7389 (XL-TankSensor-WR)** connects to your existing ESP32 screw-terminal adapter and soldered EPLZON 17×10 junction board from [bench_breadboard_w_oled_plan.md](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/prompts-plans/bench_breadboard_w_oled_plan.md#L540-L607). Use the buttons at the top of the diagram to toggle between the swap changes, full active rails, and an optional sleep power-cutoff switch:

<agent-embed src="file:///Users/jcachat/.gemini/antigravity/brain/0aaac87f-9621-4336-b29e-ab0303f4fe60/MB7389_wiring_diagram.html"></agent-embed>

---

### Step 1: Disconnect the JSN-SR04T (5 wires removed)
Leave `R1` (1 kΩ), `R2a` (2.2 kΩ), and `R2b` (22 kΩ) soldered on the junction board — they sit harmlessly idle once disconnected.
- Remove JSN-SR04T **VCC** from junction board **`15H`** (`5V` strip) — **leave `15H` empty**.
- Remove JSN-SR04T **GND** from junction board **`9D`** (`GND` strip) — reused below.
- Remove JSN-SR04T **Echo** from **`1C`** **and** remove the jumper from **`5D` → ESP32 `D18` (`R7`)** (bypasses the 5 V→3.3 V divider).
- Remove JSN-SR04T **Trig** from **ESP32 `D5` (`R8`)** — reused below.

Everything else on your node (TP4056, Pololu U3V16F5, battery/solar dividers `D34`/`D35`, rain gauge `D27`, and OLED `D21`/`D22`/`17B`) stays untouched.

---

### Step 2: Connect the MaxBotix MB7389 (4 wires used)

| MB7389 Pin | Function | Wire Color (MB7954 cable) | Connect To | Notes |
|---|---|---|---|---|
| **Pin 6** | **`V+`** (Power) | Red | Junction board **`17D`** (`3V3` strip) | **Use `3V3`, NOT `5V` (`15H`)** — see warning below. |
| **Pin 7** | **`GND`** | Black (+ bare shield drain) | Junction board **`9D`** (`GND` strip) | Reuses JSN-SR04T GND hole. Connect cable shield drain to `GND` at the node end only. |
| **Pin 4** | **`F/T`** (Trigger) | Green | **ESP32 `D5` (`R8`)** direct | Reuses JSN-SR04T Trig terminal. Pull LOW to stop ranging; pulse HIGH ≥ 20 µs for a reading. |
| **Pin 5** | **`TX`** (Serial Out) | Blue | **ESP32 `D18` (`R7`)** direct | Direct to terminal (no divider). ESP32 `Serial2` RX maps directly onto GPIO 18 at 9600-8N1. |
| **Pin 1** | `RX` | White | *Leave unconnected* | Insulate exposed end (heat-shrink/tape). |
| **Pin 2** | `AE` | Orange | *Leave unconnected* | Insulate exposed end. |
| **Pin 3** | `AV` | Brown | *Leave unconnected* | Insulate exposed end. |

---

### Important Hardware Notes Before Ordering / Wiring
1. **Why `3.3 V` (`17D`) instead of `5 V` (`15H`):**
   - The MB7389 is rated **2.5 V – 5.0 V max**, and your Pololu U3V16F5 `VOUT` measured **5.01 V** (spec up to 5.2 V), which exceeds its rating.
   - Powering at **3.3 V** also makes Pin 5 (`TX`) native **3.3 V logic**, so it wires straight to `D18` with no voltage divider.
2. **Avoid the 4–20 mA factory option:** Make sure you order the standard **2.5–5.0 V** MB7389 (voltage/serial outputs). The optional 4–20 mA variant requires **9–36 V DC** and won't run off your 3.3 V / 5 V rails.
3. **Optional 100 µF decoupling capacitor:** MaxBotix recommends a `100 µF` electrolytic capacitor across `V+` (`+` leg in open hole **`17E`**) and `GND` (`−` leg to ESP32 `GND` terminal `R14`, since all 10 holes in column 9 are occupied) to smooth acoustic ping current spikes on the 3.3 V rail.
4. **Optional deep-sleep power switch (3rd tab in diagram):** The MB7389 averages ~**12.2 mA** while active (vs ~3 mA for the MB7389). If winter solar charging is tight, adding a logic-level P-channel MOSFET (e.g., AO3401) with a 10 kΩ pull-up on **`17D` → Pin 6 `V+`**, controlled by spare terminal **`D19` (`R6`)**, drops sensor sleep draw to **0 µA**.

No firmware changes have been made yet — once you decide whether to order it and have the sensor in hand, we can add the `Serial2` driver on `D5`/`D18`.