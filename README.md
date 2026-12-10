# Beeometric

*Biometrics for your beehive.*

**Beeometric** (pronounced "bee-oh-metric") is a play on *biometric*, the
measuring of living things. Here the living thing is a bee colony.

Beeometric is a DIY sensor rig for honey bee hives that you build yourself from
off-the-shelf parts. It measures hive weight, temperature, humidity and sound,
and sends the data to the [BEEP](https://beep.nl) platform and, optionally, to
Home Assistant.

The firmware is built with [ESPHome](https://esphome.io).

## Purpose

- Track hive weight over time (nectar flow, winter stores, swarming).
- Track the climate inside and outside the hive.
- Measure hive sound (volume and frequency bands) as an indicator of colony activity.
- Raise a swarm alarm when the weight suddenly drops.

## Hardware

| Part | Function | Connection |
|---|---|---|
| ESP32 DevKit (`esp32dev`) | Microcontroller with WiFi | – |
| 4 × 50 kg load cells + HX711 | Hive weight | DOUT GPIO16, CLK GPIO4 |
| SHT30 | Temperature and humidity, top of hive | I2C 0x44 (SDA 21, SCL 22) |
| 2 × DS18B20 | Temperature, middle of hive and outside | OneWire GPIO26 |
| I2S MEMS microphone (e.g. INMP441) | Hive sound, FFT analysis | SCK GPIO32, WS GPIO25, SD GPIO33 |
| SSD1306 OLED 128×64 | Local display | I2C 0x3C (SDA 21, SCL 22) |
| Push button | Display menu / tare | GPIO15 (to GND) |

### Wiring

```mermaid
flowchart LR
    subgraph ESP["ESP32 DevKit"]
        I2C["GPIO21 SDA<br/>GPIO22 SCL"]
        OW["GPIO26 OneWire"]
        HXP["GPIO16 DOUT<br/>GPIO4 CLK"]
        I2S["GPIO32 SCK<br/>GPIO25 WS<br/>GPIO33 SD"]
        BTN["GPIO15<br/>internal pull-up"]
    end

    subgraph I2CBUS["I2C bus (shared)"]
        SHT["SHT30<br/>0x44<br/>temp + humidity, top"]
        OLED["SSD1306 OLED<br/>0x3C<br/>128×64"]
    end

    subgraph OWBUS["OneWire bus (shared)"]
        DS0["DS18B20 (index 0)<br/>middle of hive"]
        DS1["DS18B20 (index 1)<br/>outside"]
    end

    subgraph SCALE["Scale"]
        HX["HX711<br/>amplifier"]
        LC["4 × 50 kg<br/>load cells"]
    end

    MIC["I2S MEMS mic<br/>L/R → GND (left channel)"]
    PB["Push button<br/>to GND"]

    I2C --- SHT
    I2C --- OLED
    OW --- DS0
    OW --- DS1
    HXP --- HX
    HX --- LC
    I2S --- MIC
    BTN --- PB
```

The two DS18B20 sensors share one bus. Which one counts as "middle" and which as
"outside" can be swapped with a switch in Home Assistant.

### Data flow

```mermaid
flowchart LR
    S["Sensors"] --> ESP["ESP32<br/>(ESPHome)"]
    ESP -- "every 10 min,<br/>or on weight drop" --> BEEP["BEEP<br/>api.beep.nl"]
    ESP -- "ESPHome API (live)" --> HA["Home Assistant"]
    ESP --> OLED["OLED display"]
    ESP -. "fallback WiFi network<br/>+ setup page" .-> PHONE["Phone / laptop<br/>(WiFi setup)"]
```

## Getting started

You need Python 3 and git.

1. Get the code:

   ```sh
   git clone https://github.com/Beeometric/Beeometric.git
   cd Beeometric
   ```

2. Create a virtual environment, activate it and install the tools:

   ```sh
   python3 -m venv .env
   source .env/bin/activate        # Windows: .env\Scripts\activate
   pip install -r requirements.txt
   ```

   Activate it again in every new terminal.

3. Create a secrets file for the hive and fill it in:

   ```sh
   cp secrets/secrets_example.yaml secrets/secrets_<owner>_<n>.yaml
   ```

   | Key | Value |
   |---|---|
   | `api_key` | `openssl rand -base64 32` |
   | `ota_pass` | Password for WiFi updates |
   | `beep_key` | Device key from the BEEP app |
   | `node_name` | Hostname: lowercase, digits, dashes |
   | `hive_name` | Name in Home Assistant and on the display |

   For a rig already in use, keep its current names, or its saved settings
   are lost. Files in `secrets/` are not committed.

4. Select the file in `rigg-7.yaml` (the `!include` line). Check it before
   every flash, or the rig gets another hive's identity.

5. Build and flash:

   ```sh
   esphome config rigg-7.yaml   # validate only
   esphome run rigg-7.yaml
   ```

   The first build takes several minutes. The first flash must be over USB
   (on Linux you need the `dialout` group, `uucp` on Arch); later ones can go
   over WiFi. `esphome logs rigg-7.yaml` shows the log.

6. Connect to the "`<hive_name>` Fallback" WiFi and enter your WiFi details
   on the page that opens (or `http://192.168.4.1`).

7. Calibrate the scale and the temperature compensation (below).

8. Optional: add the rig to Home Assistant (below).

## How it works

- Measurements are uploaded to BEEP every 10 minutes by default. The interval
  can be changed in Home Assistant.
- If the rig can't connect to a known WiFi network, it opens its own fallback
  network. Its setup page (the captive portal) is used to enter WiFi details.
- Tare, calibration and other settings are stored on the device and
  survive firmware updates.

## Adding the rig to Home Assistant (optional)

Home Assistant is not required: the rig uploads to BEEP on its own. Add it
if you want live values, history graphs, and the settings (send interval,
swarm alarm, calibration) in Home Assistant.

You need the rig on WiFi (step 6 above), on a network Home Assistant can
reach, and the `api_key` from the rig's secrets file.

1. In Home Assistant, open **Settings → Devices & services**.
2. If the rig shows up under **Discovered** as `<node_name>`, press **Add**
   (or **Configure**). Otherwise press **Add integration**, choose **ESPHome**
   and enter the host `<node_name>.local` (or the rig's IP address), port
   `6053`.
3. When asked for the encryption key, paste the `api_key` value from
   `secrets/secrets_<owner>_<n>.yaml` (without the quotes).
4. Pick an area. The rig appears as a device named `<hive_name>` with its
   sensors, settings and buttons.

Good to know:

- The ESPHome integration is built into Home Assistant; the ESPHome
  add-on/dashboard is not needed.
- If `api_key` changes, Home Assistant asks for the new key
  (**Reconfigure** on the ESPHome entry). If `node_name` changes, Home
  Assistant sees a new device and the old history stays on the old one.
- If the rig can't be found by name, use its IP address (shown in the
  router's list of connected devices).

## Calibrating the scale

Done on the rig's web page (`http://<node_name>.local`) or in Home Assistant.
No firmware build needed. You need one or two known weights.

1. Turn on **Unlock Calibration (5 min)**.
2. Empty scale → press **Calibrate Zero**.
3. Enter the first known weight in **Calibration Weight 1 (kg)**, put it on the
   scale, wait ~15 s for a new reading → press **Calibrate Weight 1**.
4. Optional, for better accuracy: the same with a heavier weight using
   **Calibration Weight 2 (kg)** and **Calibrate Weight 2**.
5. Check **Calibration Status**, then **tare** the scale again.

Known raw values can also be typed directly into **Calibration Raw 0/1/2**.
Setting a calibration weight to 0 disables that point. Until the scale has at
least 2 points it reports no weight (the display shows "--").

## Calibrating the temperature compensation (Auto Temp Cal)

Load cells drift with temperature; **Temp Compensation** (kg/°C) corrects it.
Measure it before a hive goes on the scale:

1. Calibrate the weight first.
2. Put a constant load on the scale, in the shade, where nothing touches it.
   Use something that doesn't soak up water (e.g. stones in a plastic bag).
3. Turn on **Auto Temp Cal (Static Load)**.
4. Wait 24–48 h until **Auto Temp Cal Status** shows `Ready: …`.
5. Turn on **Unlock Calibration** and press **Apply Temp Comp Suggestion**.

`Ready` needs 6 h of data, a 5 °C temperature swing and a clear (or
negligible) drift. Other states:

- `Collecting`: not enough data yet.
- `Unclear fit`: weight doesn't follow temperature. Mount the outside sensor
  by the load cells and start again.
- `Out of range`: over ±0.20 kg/°C. Check the hardware.

Short bumps are ignored. Moving the load, changing the weight calibration or
a reboot starts the session over.

## Disclaimer

> [!NOTE]
> *Beeometric is an independent DIY project. It is not affiliated with,
> endorsed by or supported by BEEP or the BEEP foundation in any way. It only
> uses BEEP's public API to upload measurements. For questions about this rig,
> open an issue here rather than contacting BEEP.*
