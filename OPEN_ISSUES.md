# Open issues

Known issues and decisions that are still open. Remove an item when it is
resolved or decided.

## Before deploying the new firmware

- **Every rig must be calibrated after the update.** Calibration is now done
  on the rig (web page / HA, see README) and no longer in the secrets files.
  Until a rig is calibrated it reports no weight to BEEP. Rigs with known
  values (e.g. Rigg 7: raw 5370 → 0 kg, 875268 → 33.8 kg, 1754357 → 68.6 kg)
  can have them typed into "Calibration Raw 0/1/2" and "Calibration Weight 1/2".
  Tare again after calibrating.
- **Guessed hive names.** Secrets files marked `TODO: verify` have guessed
  `node_name`/`hive_name`. They must match what is flashed on the rig, or the
  rig's saved settings (tare, compensation, mic gain …) are lost.
- **Hive 1/2 name mismatch for one owner.** The original file had `node_name: <owner>_1`
  with `kupa_name: "<Owner> 2"` (now `hive_name`). Both of that owner's new files
  currently use "<Owner> 2".
- **Hostnames changed (`_` → `-`).** The first OTA update of each deployed rig
  must target the old name or the IP address (see the comment in each secrets
  file). Home Assistant will see the rig as a new device.
- **Test the BEEP upload on one rig.** Uploads moved from `/api/sensors_auth`
  (with bearer token) to `/api/sensors` (key only). Verified 2026-12-04 with
  curl using one rig's key: HTTP 201 "saved", and all 18 fields are known
  BEEP measurement types. Still to check from a real rig: the log and the
  sensor "BEEP Last Upload OK".
- **The test upload of 2026-12-04 is in BEEP** (a "test" hive):
  weight 42.17 kg, t 34.5, t_i 31.2, h 62, t_1 0.0, rssi -67, s_tot 48.3 and
  made-up sound bins. Delete it in BEEP if it disturbs the data.
- **`bv` is always sent as "5.0".** BEEP reads `bv` as battery voltage, so
  every upload reports a fake 5.0 V.
- **Entity names changed from Swedish to English.** On the first flash of
  each deployed rig, these settings reset to their defaults (they are stored
  by entity name): Temp Compensation (0.01), Sound Calibration dB (0.0),
  Send Interval (10 min), Swarm Alarm Sensitivity (0.5 kg). Note any changed
  values before updating, and set them again afterwards. Tare, Dallas swap and
  Mic Gain are kept. Home Assistant entity IDs change too (dashboards and
  automations that use them need updating); history stays under the old IDs.
- **Not tested on hardware.** All changes are compile-tested only.
- **Re-tare deployed rigs once after updating.** Old firmware could store a
  tare temperature of 0.0 °C by mistake; it can't be told apart from a real one.

## Waiting for a decision

- **Temperature compensation factor (0.01 kg/°C).** Was it measured? If not,
  consider starting at 0 until it has been. *(Team is checking.)* Can now be
  measured with Auto Temp Cal.
- **Sound: peak hold or average?** Each value sent to BEEP is the highest
  reading since the last upload, per band. A single noise (car, knock) sets the
  value for a whole period. Average, or both, may describe colony activity
  better. Changes what the data means.
- **Sound: DC offset in the volume (dB) value.** The microphone's constant
  offset is included in the RMS, inflating the dB value by a rig-specific
  amount. Fixing it changes the level of the data (break in continuity).
- **Swarm alarm behaviour.** The rig only sends an extra upload (max one per
  cycle) when the weight drops; any actual alarm must be configured in BEEP
  (alert rules). It also triggers on inspections and harvests.

## Known, not fixed (by choice for now)

### Setup / WiFi
- **Samsung phones can't open the captive portal.** Cause unknown; needs a test
  with a Samsung phone and a rig on USB. Workarounds: set up with another
  device, or pre-configure WiFi before delivery.
- **Improv (WiFi setup over Bluetooth/USB)** as an alternative to the portal.
- The fallback WiFi network is open (no password), by choice.

### Core (`module_common_core_v2.yaml`)
- WiFi `reboot_timeout` is the default 15 min (not while a phone is connected
  to the fallback network). Wipes the sound peaks when home WiFi is down.
- The built-in web page has no password; anyone on the home network can tare
  or change settings.
- ESP-IDF version is `recommended` (not pinned) → builds may differ over time.
- All rigs share the same API encryption key and OTA password.

### Display (`module_display_white_v2.yaml`)
- No feedback while holding the button for a long-press tare.
- Weight page shows no "kg".
- Temperature page doesn't show outside temperature or humidity.
- The display is redrawn every 2 s even when off (extra I2C traffic).
- GPIO15 is a strapping pin (compile warning; harmless with this wiring).
- The WiFi setup text is static; risk of OLED burn-in if a rig is offline for days.

### BEEP upload (`module_beep_fft_v2.yaml`)
- The first upload after boot (~30 s) is sent before the Dallas sensors have
  read (60 s), so it has no temperatures.
- The FFT start check uses the uptime sensor (updates every 60 s), so FFT
  actually starts after ~60 s rather than 30 s.
- The entity "Volume RMS" actually shows the peak since the last upload.
  Renaming it would reset its history in Home Assistant.

### Scale (`module_scale_4x50_v2.yaml`)
- **Auto Temp Cal is lost on reboot** (power cut, update, or WiFi down
  > 15 min). Not saved, by choice.
- **Auto Temp Cal ignores thermal lag.** Lagging load cells give "Unclear fit".
- **Auto Temp Cal on live hives** (phase 2 of GitHub issue #1) is not done.

### Sound (`beep_fft_v2.h`)
- The "dB SPL approximation" is a relative level, not calibrated dB SPL.

### Main file (`rigg-7.yaml`)
- The hive is selected by editing the `!include` line. Forgetting to change it
  flashes another hive's identity (name, BEEP key) onto a rig, and its data
  ends up in the wrong hive in BEEP. Always double-check the line before flashing.

### Project
- Not a git repository yet. `.gitignore` files are in place (`.env/`,
  `.esphome/`, and all of `secrets/` except the example).
- No automated tests (config validation per hive, secrets checks).
