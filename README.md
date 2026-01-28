# ESP32 JVC LANC & MQTT Bridge

This project provides a robust ESP32 firmware to control JVC camcorders via the **LANC (Control-L)** protocol over **WiFi/MQTT**. It is specifically designed for seamless integration with **Home Assistant**.

## Features

* **Full MQTT Control:** Control your camera remotely via WiFi.
* **Home Assistant Auto-Discovery:** Automatically creates Buttons, Switches, and Sliders in HA. No YAML configuration required.
* **JVC Specific Logic:** Uses optimized bit-timing (102µs) and specific command repetition logic required for JVC hardware.
* **Advanced Zoom Control:**
    * **Step Zoom:** Fast and Slow discrete steps.
    * **Continuous Zoom:** "Drive" mode for smooth, continuous camera rides.
    * **Speed Slider:** Dynamic speed adjustment (0-7) via MQTT/Home Assistant.
* **Focus Control:** Toggle Auto Focus or use fine-grained Manual Focus (Near/Far).
* **Multi-Device Support:** Generates unique IDs based on the ESP32 MAC address, allowing multiple controllers to coexist on the same broker.

## Hardware Setup

* **Microcontroller:** ESP32 (Tested on ESP32-S2, compatible with standard ESP32).
* **Pins (Default):**
    * `GPIO 17`: **TX** (Output to Camera)
    * `GPIO 18`: **RX** (Input from Camera / Sync)
    * `GPIO 2`: **Status LED**
* **Logic Level:** The firmware is designed for inverted logic circuits (e.g., "MotorizedHead" schematic) where writing `HIGH` to the TX pin pulls the LANC bus `LOW` (Active).

## Installation

1.  **Clone the Repository:**
    ```bash
    git clone [https://github.com/your-username/esp32-lanc-jvc.git](https://github.com/your-username/esp32-lanc-jvc.git)
    ```

2.  **Configure Secrets:**
    Create a file named `include/secrets.h`. **Do not** commit this file to Git.
    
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
    Open the project in **PlatformIO** (VS Code) and upload the firmware to your ESP32.

## Usage

Once connected, the device will publish to the topic structure `camera/lanc_<DEVICE_ID>/...`.

### Home Assistant
Go to **Settings > Devices & Services > MQTT**. You will see a new device named **"LANC Remote <ID>"**. It provides:
* **Buttons:** Record, Stop, Zoom In/Out (Continuous & Step), Focus.
* **Number/Slider:** Zoom Speed (0-7).

### Manual MQTT Topics
* **Command Topic:** `camera/lanc_<ID>/cmd`
    * Payloads: `rec`, `stop`, `zoom_in_cont`, `zoom_out_cont`, `focus_auto`, `focus_near`, etc.
* **Speed Topic:** `camera/lanc_<ID>/set_speed`
    * Payloads: `0` to `7`

## License
MIT License - Use at your own risk.
