<div align="center">

# 🚨 ESP32 Smart Intrusion Alarm

### A motion- and distance-aware IoT alarm system with real-time MQTT telemetry and a Node-RED dashboard

[![ESP32](https://img.shields.io/badge/ESP32-DevKit_C_v4-E7352C?style=for-the-badge&logo=espressif&logoColor=white)](https://www.espressif.com/en/products/socs/esp32)
[![Arduino](https://img.shields.io/badge/Arduino-PlatformIO-00979D?style=for-the-badge&logo=arduino&logoColor=white)](https://www.arduino.cc/)
[![MQTT](https://img.shields.io/badge/MQTT-PubSubClient-660066?style=for-the-badge&logo=mqtt&logoColor=white)](https://mqtt.org/)
[![Node-RED](https://img.shields.io/badge/Node--RED-Dashboard-8F0000?style=for-the-badge&logo=node-red&logoColor=white)](https://nodered.org/)
[![Wokwi](https://img.shields.io/badge/Wokwi-Simulation-FFCA28?style=for-the-badge&logo=wokwi&logoColor=black)](https://wokwi.com/)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](https://opensource.org/licenses/MIT)

[**▶ Run it on Wokwi**](https://wokwi.com/projects/463846840299118593) · [**📺 Watch Demo**](https://drive.google.com/drive/folders/1mR5Iom37myokY9Md816iAr25Cug5ilzr?usp=sharing) · [**🐛 Report Bug**](../../issues)

</div>

---

## 📖 Overview

A complete IoT alarm built around an **ESP32**, a **PIR motion sensor** and an **HC-SR04 ultrasonic rangefinder**. When motion is detected and an object is within 0–200 cm, the device fires a visual alarm on an RGB LED that blinks every 500 ms — driven by a hardware **timer interrupt (ISR)**, not `delay()`. Telemetry is streamed over **MQTT** to a Node-RED dashboard where you can watch live distance, system state, and remotely override the LED and its color.

> Think of it as a tiny, no-buzzer security node you can drop on a desk and control from any browser on the network.

---

## ✨ Features

- 🎯 **Dual-sensor logic** — alarm fires only when motion **and** proximity (0–200 cm) coexist
- ⏱ **Hardware Timer ISR** — 500 ms LED blink off the CPU's hot path; `loop()` stays free
- 🌈 **Context-aware RGB feedback** — red (≤50 cm), yellow (50–120 cm), green (120–200 cm)
- 📡 **MQTT pub/sub** — four topics for distance, status, LED control and color control
- 🖥 **Live Node-RED dashboard** — gauge, status panel, ON/OFF and color buttons
- 🎨 **Manual color override** — 7 preset colors + AUTO mode, switchable from the dashboard
- 🧵 **`volatile` flags** — safe shared state between `loop()` and the ISR
- 📶 **Headless Wi-Fi** — Wokwi-GUEST out of the box, free public broker, zero config

---

## 🧠 How It Works

```
┌──────────┐    motion?     ┌────────────┐   MQTT publish    ┌─────────────┐
│   PIR    │───────────────▶│            │──────────────────▶│             │
└──────────┘                │            │  distance, state  │             │
                            │   ESP32    │                   │   Broker    │
┌──────────┐    distance    │            │   MQTT subscribe  │             │
│ HC-SR04  │───────────────▶│            │◀──────────────────│             │
└──────────┘                │            │  LED / color cmd  └──────┬──────┘
                            │            │                          │
                            │  500ms ISR │                          │
                            │     ↓      │                          ▼
                            │  RGB LED   │                  ┌─────────────┐
                            └────────────┘                  │  Node-RED   │
                                                            │  Dashboard  │
                                                            └─────────────┘
```

**Decision loop** (runs every 500 ms):
1. Read PIR — if HIGH, stamp `lastMotionTime`
2. Read HC-SR04 — get distance in cm
3. Publish distance + JSON status to broker
4. If motion within the last 5 s **and** distance ∈ (0, 200] cm → set `alarmActive = true`
5. The hardware timer ISR toggles the RGB LED every 500 ms while `alarmActive` is set
6. Inbound MQTT messages can flip the LED off, or switch the color from AUTO to a manual preset

---

## 🛠 Hardware

| Component | Qty | Role |
|---|:-:|---|
| ESP32 DevKit C v4 | 1 | Dual-core MCU, Wi-Fi, MQTT client |
| HC-SR04 | 1 | Ultrasonic rangefinder (2–400 cm) |
| PIR Motion Sensor | 1 | Passive infrared occupancy detector |
| RGB LED (common cathode) | 1 | Visual alarm — PWM-driven, 16M colors |
| 1 kΩ Resistor | 3 | Current-limiting for each LED channel |
| Breadboard + jumpers | — | Connections |

### Pin Map

| Signal | ESP32 GPIO | Note |
|---|:-:|---|
| HC-SR04 `TRIG` | `5` | Output, 10 µs trigger pulse |
| HC-SR04 `ECHO` | `18` | Input, `pulseIn` with 30 ms timeout |
| PIR `OUT` | `19` | Input, HIGH = motion |
| RGB `R` | `25` | PWM, 5 kHz / 8-bit |
| RGB `G` | `26` | PWM, 5 kHz / 8-bit |
| RGB `B` | `27` | PWM, 5 kHz / 8-bit |

> **Power:** sensors run off 5 V from the ESP32; the RGB LED common cathode goes to GND through the breadboard rail.

---

## 📡 MQTT API

**Broker:** `broker.hivemq.com:1883` · **Wi-Fi:** `Wokwi-GUEST` (no password)

| Topic | Direction | Payload | Description |
|---|:-:|---|---|
| `<id>/mesafe` | ⬆ publish | `"42.5"` | Live distance in cm |
| `<id>/durum` | ⬆ publish | JSON | Full system state (see below) |
| `<id>/led` | ⬇ subscribe | `ON` / `OFF` | Enable / disable the blinker |
| `<id>/renk` | ⬇ subscribe | string | `AUTO`, `RED`, `GREEN`, `BLUE`, `YELLOW`, `CYAN`, `MAGENTA`, `WHITE` |

**Status payload example:**
```json
{
  "mesafe": 42.5,
  "alarm":  1,
  "led":    1,
  "mod":    "AUTO",
  "r": 255, "g": 0, "b": 0
}
```

---

## ⏱ The Timer ISR

`delay()` is a hack — it freezes the loop, blocks MQTT, and drifts. This project uses ESP32's `hw_timer_t` with a 1 MHz tick and a 500 000 µs alarm to toggle the LED inside a real ISR:

```cpp
void IRAM_ATTR onTimer() {
  if (alarmActive && ledEnabled) {
    ledState = !ledState;
    if (ledState) {
      ledcWrite(redPin,   autoColorMode ? autoR : manualR);
      ledcWrite(greenPin, autoColorMode ? autoG : manualG);
      ledcWrite(bluePin,  autoColorMode ? autoB : manualB);
    } else {
      ledcWrite(redPin, 0); ledcWrite(greenPin, 0); ledcWrite(bluePin, 0);
    }
  } else {
    ledcWrite(redPin, 0); ledcWrite(greenPin, 0); ledcWrite(bluePin, 0);
    ledState = false;
  }
}

// In setup():
timer = timerBegin(1000000);              // 1 MHz → 1 tick = 1 µs
timerAttachInterrupt(timer, &onTimer);
timerAlarm(timer, 500000, true, 0);       // 500 ms, auto-reload
```

`IRAM_ATTR` keeps the handler in RAM so it doesn't stall on flash. Shared flags (`alarmActive`, `ledEnabled`, `ledState`, color values) are `volatile` so the compiler doesn't cache them across the ISR boundary.

---

## 🚀 Quick Start

### 1. Simulate the circuit

[Open the project on Wokwi →](https://wokwi.com/projects/463846840299118593)

Hit ▶. The PubSubClient library is declared in `libraries.txt` and will be pulled automatically.

### 2. Run Node-RED locally

```bash
npm install -g --unsafe-perm node-red
node-red
```

Open <http://127.0.0.1:1880>, then install the dashboard nodes from the palette:

- Menu (☰) → **Manage palette** → **Install** → search `node-red-dashboard` → **Install**

### 3. Import the flow

Menu (☰) → **Import** → select `flows.json` → **Import** → **Deploy**.

The dashboard lives at <http://127.0.0.1:1880/ui>.

### 4. Try it

1. Click the PIR on Wokwi to trigger motion
2. Drag the HC-SR04 distance slider into the 0–200 cm window
3. The RGB LED starts blinking; the gauge tracks the distance live
4. Tap **LED Kapat** to silence the blinker; **LED Aç** brings it back
5. Pick a color (or **AUTO**) from the color group

---

## 🖥 Dashboard

Three groups on a single tab:

- **Sensors** — semicircular gauge, 0–400 cm, red/yellow/green zones
- **Renk Seçimi** — AUTO + manual color buttons
- **Sistem Durumu** — live JSON-rendered system state

---

## 📂 Project Structure

```
.
├── sketch.ino          # ESP32 firmware (Arduino C++)
├── diagram.json        # Wokwi circuit definition
├── libraries.txt       # Wokwi auto-installed deps (PubSubClient)
├── wokwi-project.txt   # Wokwi project link
├── flows.json          # Node-RED flow (importable)
└── README.md           # You are here
```

---

## ⚙️ Configuration

All knobs live at the top of `sketch.ino`:

```cpp
const char* ssid       = "Wokwi-GUEST";
const char* password   = "";
const char* mqttServer = "broker.hivemq.com";
const int   mqttPort   = 1883;
const char* studentNo  = "<your-id>";   // becomes the topic prefix
```

To use a different broker (e.g. `test.mosquitto.org`), just swap `mqttServer`. Don't forget to update the broker config inside `flows.json` too.

---

## 🐛 Troubleshooting

| Symptom | Fix |
|---|---|
| Dashboard is empty | Make sure Wokwi is running and serial shows `MQTT baglandi`. Re-deploy the flow. |
| Gauge / button nodes missing | Install `node-red-dashboard` from the palette and restart Node-RED. |
| LED won't blink | Both conditions must hold: PIR HIGH **and** distance in (0, 200] cm. |
| MQTT `rc=-2` | Wi-Fi not up yet, or broker unreachable. Retry, or switch broker. |
| LED stuck on one color | You're in MANUAL mode — send `AUTO` on `<id>/renk`. |

---

## 📚 References

- [Wokwi Timer API](https://docs.wokwi.com/chips-api/time)
- [ESP32 + Node-RED (FlowFuse)](https://flowfuse.com/blog/2024/11/esp32-with-node-red/)
- [PubSubClient](https://github.com/knolleary/pubsubclient)
- [node-red-dashboard](https://flows.nodered.org/node/node-red-dashboard)
- [ESP32 Technical Reference Manual](https://www.espressif.com/sites/default/files/documentation/esp32_technical_reference_manual_en.pdf)

---

## 📄 License

Released under the [MIT License](LICENSE). Use it, fork it, ship it.

<div align="center">

**If this helped, drop a ⭐ — it's free and it makes my day.**

</div>
