# ESP32 JVC LANC & MQTT Bridge

This project provides a professional ESP32 firmware to control JVC camcorders via the **LANC (Control-L)** protocol over **WiFi/MQTT**. It is specifically designed for seamless integration with **Home Assistant** and robust "headless" operation.

**Repository:** [https://github.com/tostmann/esp32_mqtt2lanc](https://github.com/tostmann/esp32_mqtt2lanc)

## Key Features

* **Full MQTT Control:** Remote control for Record, Zoom (Step & Continuous), and Focus.
* **Home Assistant Auto-Discovery:** Automatically creates Buttons, Sliders, and Status sensors in HA.
    * **Manufacturer:** busware.de
    * **Model:** ESP32 LANC Interface
* **Robust JVC Logic:** Uses optimized bit-timing (102µs) and specific command repetition logic required for JVC hardware.
* **Smart Status Tracking:** Reads the camera's bidirectional data line to detect "Record" vs "Stop" state accurately (evaluating Status Byte 2).
* **Advanced Zoom Control:**
    * **Step Zoom:** Fast and Slow discrete steps.
    * **Continuous Zoom (Drive Mode):** Smooth, continuous camera rides with adjustable speed.
    * **Speed Slider:** Dynamic speed adjustment (0-7) via MQTT/Home Assistant.
* **Reliability Features:**
    * **Watchdog Timer (WDT):** Automatically reboots the ESP32 if the system freezes (e.g., WiFi hangs) for >15 seconds.
    * **Powerbank / Headless Mode:** Starts immediately without waiting for a USB Serial connection (perfect for battery operation).
    * **LWT (Last Will and Testament):** Reports `offline` status to Home Assistant immediately if the connection is lost/power is cut.

## Hardware Setup

* **Microcontroller:** ESP32 (Tested on ESP32-S2, compatible with standard ESP32).
* **Pins (Default):**
    * `GPIO 17`: **TX** (Output to Camera)
    * `GPIO 18`: **RX** (Input from Camera / Sync)
    * `GPIO 2`: **Status LED**
* **Logic Level:** The firmware is designed for **inverted logic circuits** (e.g., "MotorizedHead" schematic) where writing `HIGH` to the TX pin pulls the LANC bus `LOW` (Active).

## Installation

1.  **Clone the Repository:**
    ```bash
    git clone https://github.com/tostmann/esp32_mqtt2lanc.git
    ```

2.  **Configure Secrets:**
    Find a file named `include/secrets.h`. **Do not** commit this file to Git.

    ```cpp
    #ifndef SECRETS_H
    #define SECRETS_H

    #define WIFI_SSID "YOUR_WIFI_NAME"
    #define WIFI_PASS "YOUR_WIFI_PASSWORD"

    #define MQTT_SERVER "192.168.1.XXX"
    #define MQTT_PORT 1883
    #define MQTT_USER ""   // Leave empty if not used
    #define MQTT_PASS ""   // Leave empty if not used

    #endif
    ```

3.  **Build & Upload:**
    Open the project in **PlatformIO** (VS Code) and upload the firmware.

## Usage

The device generates a unique ID based on its MAC address (e.g., `E846A0...`).
Topics follow the scheme: `camera/lanc_<DEVICE_ID>/...`.

### Home Assistant
Go to **Settings > Devices & Services > MQTT**. You will see a new device named **"LANC Controller <ID>"**.
It provides:
* **Controls:** Record, Stop, Zoom In/Out (Fast/Cont), Focus (Auto/Near/Far).
* **Configuration:** Zoom Speed Slider (0-7).
* **Sensors:** Availability (Online/Offline).

### Manual MQTT Topics

| Topic | Payload | Description |
| :--- | :--- | :--- |
| `.../cmd` | `rec` | Toggle Recording |
| `.../cmd` | `stop` | Stop Zoom / Reset |
| `.../cmd` | `zoom_in_cont` | Start continuous Zoom In (Speed via Slider) |
| `.../cmd` | `zoom_out_cont` | Start continuous Zoom Out (Speed via Slider) |
| `.../cmd` | `focus_auto` | Toggle Auto Focus |
| `.../cmd` | `focus_near` / `far` | Manual Focus Step (Fine) |
| `.../set_speed` | `0` - `7` | Set Zoom Speed |
| `.../availability` | `online` / `offline` | Device Status (LWT) |

## License
MIT License - Use at your own risk.
