# ESPHome for the BFT B-Eba Wi-Fi EVO module

Replacement [ESPHome](https://esphome.io) firmware for the **BFT B-Eba Wi-Fi EVO** module, the ESP32-based Wi-Fi add-on for BFT gate operators. The module talks to the gate control board over BFT's U-Link serial bus. With this firmware it reports to [Home Assistant](https://www.home-assistant.io) directly over the local network, with no BFT cloud and no BFT app.

In Home Assistant you get:

* a **gate cover** with open, close, stop and the live position;
* **buttons** for every command the BFT app offered;
* **diagnostics**: control board firmware, error codes and alarm history.

> [!WARNING]
> **Read this before you start.**
> * This project is not affiliated with, endorsed by or supported by BFT S.p.A. "BFT", "B-Eba" and product names are trademarks of their owners.
> * Flashing **replaces the stock firmware**. The BFT app, the BFT cloud and the module's Bluetooth control stop working until you restore your backup.
> * You do this **at your own risk**. A gate is heavy moving machinery. Safety functions (photocells, obstacle detection, force limits) stay in the control board and are not touched. Still, test with someone watching the gate.
> * The `write_eeprom` and `send_raw_ulink` actions can change your control board's configuration. Do not use them unless you know exactly what you are writing.

## Status

| | |
| :--- | :--- |
| **Tested on** | BFT Deimos Ultra BT A600 sliding gate operator, control board reporting `Merak 600 v3.14`, single motor |
| **Stock module firmware replaced** | BebaEvo v5.0.3 (ESP32-D0WD-V3, 16 MB flash) |
| **ESPHome** | 2026.11 and 2026.12 (Home Assistant ESPHome Device Builder) |

Verified on that gate:

* U-Link communication, board firmware string, status, error code and alarm history
* Full open and close cycles, with the position tracked live from 0 to 100 and back
* Pedestrian opening: the gate opens to the pedestrian width (position ~20) and stops there
* *Stop* in the middle of a movement, and *Close*/*Open* again from there
* Reversal by command in both directions
* *Start* (step-by-step): open → stop → close
* Radio remote: open → stop → close, with Home Assistant following each step
* Setting a position from Home Assistant: the gate stopped at 51 % for a 50 % target
* Photocell interrupted while closing: the board reverses, and Home Assistant follows it
* Photocell input bit: seen with the gate closed, open and moving
* Opening/closing state with no lag, taken from the gate state code
* *2nd radio channel*: the control board acknowledges the command. On the tested board it changed nothing visible: the gate did not move and no state code changed

Implemented but **not verified** on real hardware yet: two-motor (swing gate) boards, EEPROM write. Reports from other BFT boards are welcome. Please include the `Control Board Firmware` value.

## Hardware

![B-Eba Wi-Fi EVO module, top side](docs/img/bebaevo-board.jpg)

*The B-Eba Wi-Fi EVO module, top side: the button and the two status LEDs at the top left, the 4-pin connector at the bottom left, the ESP32-WROVER-E on the right.*

### Module pinout

These pins are what the stock firmware uses. They are already set in `bft-gate.yaml`.

| Function | ESP32 pin | Notes |
| :--- | :--- | :--- |
| U-Link TX | `GPIO5` | UART1, 38400 8N1 |
| U-Link RX | `GPIO18` | UART1, 38400 8N1 |
| Green LED | `GPIO32` | Active LOW. On while Wi-Fi and U-Link are both up |
| Red LED | `GPIO33` | Active LOW. ESPHome `status_led` (blinks on problems) |
| Button | `GPIO35` | Active LOW, input-only. Hold ≥ 5 s → factory reset; press 4× → safe mode (OTA) |

### Connecting for the first flash

The first flash has to be done over a serial cable. After that, ESPHome updates over Wi-Fi.

You need a **3.3 V USB-to-serial adapter** (CH340, CP2102, FT232 or similar) and Python [`esptool`](https://github.com/espressif/esptool) (`pip install esptool`).

The module has no programming header. On its back side (the side with the *BebaWifi LC* label) there are test pads, and wires are soldered to them. The photo shows a module labelled *BebaWifi LC rev6.1*, PCB *1364 Rev.E*, flashed on the bench, unplugged from the control board.

![Pads used for the first flash, back side of the module](docs/img/bebaevo-flash-pads.svg)

The same pads on the tested module, with the wires used for the first flash:

![Back side of the module with the pads used for the first flash](docs/img/bebaevo-flash-pads.jpg)

| Pad on the module | Connect to the adapter |
| :--- | :--- |
| 3V3 | 3.3 V |
| TX (U0TXD) | RX |
| RX (U0RXD) | TX |
| GPIO0 | GND, for the whole time you use `esptool`. In the photo a wire links it to the GND pad |
| EN (reset) | Not needed. Touch it to GND for a moment to reset the ESP32 |
| GND | GND. In the photo the pad is hidden under the joint of the black and yellow wires. The metal shield of the ESP32 module is ground too |

> The pad positions come from one module. The RX and GND pads are hidden under wires in the photo; the drawing shows where they are. Before you power anything, check them with a multimeter in continuity mode against the pins of the ESP32-WROVER-E on the front side: GND = pins 1, 15 and 38 and the metal shield, 3V3 = pin 2, EN = pin 3, GPIO0 = pin 25, RX = pin 34, TX = pin 35.

1. Unplug the module from the control board.
2. Solder the wires and connect GPIO0 to GND.
3. Power the module from the adapter. With GPIO0 held low, the ESP32 starts in download mode.
4. Make the backup and flash (steps 1 and 3 below). If `esptool` cannot connect, swap TX and RX, or touch EN to GND for a moment and try again.
5. Disconnect GPIO0 from GND, remove the wires, and plug the module back into the control board.

Power the module only from 3.3 V. **Never 5 V.**

## Installation

### 1. Back up the stock firmware

Do this first. It is your only way back to the original firmware.

```bash
tools/backup_flash.sh /dev/ttyUSB0 bft-stock-backup.bin
```

The script reads the whole 16 MB flash in chunks and retries chunks that fail. Some USB-serial adapters drop bytes on long reads. On a reliable adapter a plain `esptool --port /dev/ttyUSB0 read_flash 0 0x1000000 bft-stock-backup.bin` does the same.

Your port name will differ: `/dev/ttyUSB0` on Linux, `/dev/cu.usbserial-XXXX` on macOS, `COM3` on Windows.

> [!CAUTION]
> The backup contains **device-unique credentials**: the module's cloud certificate and private key, and your Wi-Fi settings. Keep it private. **Never publish it** or attach it to an issue. `*.bin` is in `.gitignore` for that reason.

### 2. Configure

```bash
cp secrets.yaml.example secrets.yaml
openssl rand -base64 32      # paste the output as api_encryption_key
```

Fill in your Wi-Fi details and passwords in `secrets.yaml`. In `bft-gate.yaml` you may want to change `name` / `friendly_name` under `substitutions:`.

### 3. Build and flash

**Option A: ESPHome command line**

```bash
pip install esphome
esphome run bft-gate.yaml          # choose the serial port for the first flash
```

**Option B: Home Assistant ESPHome Device Builder**

1. Copy `bft-gate.yaml` and the whole `components/` folder into your ESPHome config folder (`/config/esphome/` or `/homeassistant/esphome/`).
   * Alternatively, copy only the YAML and pull the component straight from GitHub:

     ```yaml
     external_components:
       - source: github://OmIkRoNiXz/esphome-bft-ulink@main
         components: [ bft_ulink ]
     ```
2. Add the four secrets to the Device Builder's `secrets.yaml`.
3. Choose **Install** → **Plug into this computer** (Chrome or Edge, uses WebSerial).
   * Alternatively, choose **Manual download** → *Factory format* and flash it yourself:

     ```bash
     esptool --port /dev/ttyUSB0 write_flash 0x0 bft-gate.factory.bin
     ```

     Optionally run `esptool --port /dev/ttyUSB0 erase_flash` first, once you have confirmed your backup.

### 4. Add to Home Assistant

Plug the module back into the control board. Within a minute it joins your Wi-Fi, and Home Assistant shows it under **Settings → Devices & services** as a discovered ESPHome device. Click **Add**. If you use the Device Builder, the encryption key is filled in automatically; otherwise paste your `api_encryption_key`.

If Wi-Fi does not connect, the module opens a fallback access point, `BFT-Gate-Fallback`, with a captive portal.

### 5. Check direction and position

Open and close the gate once from Home Assistant while watching it:

| Symptom | Fix in `cover:` |
| :--- | :--- |
| Home Assistant shows *Opening* while the gate closes (and the other way round) | Set `direction_from_gate_state: false` under `bft_ulink:`. Then, if it is still swapped, change `open_dir_bit` (`0` ↔ `1`) |
| Position shows 0 % when the gate is open | `invert_position: true` |
| Position never reaches 100 % | Read `Gate Position` with the gate fully open and set `position_max` to that value |

> [!NOTE]
> **Does the gate close by itself a minute or two after opening?** The control board does that, not this firmware. It is the board's automatic-close function, usually called **TCA** in the BFT menus. On the tested gate it runs after both a full opening and a pedestrian opening. *Stop* cancels the pending close; a stop through *Start (step-by-step)* does not. To turn it off or change the delay, use the buttons on the control board:
>
> 1. Press **OK** until the display shows `PARAM`, then **OK** again. Do not start with **+** or **−**: while the display is off, they open and close the gate.
> 2. Use **+ / −** to find `TCA`, press **OK**, set the delay in seconds and confirm with **OK** (`PrG` = saved).
> 3. To turn automatic closing off or on, do the same in the `LOGIC` menu: `TCA` = `0` or `1`.
> 4. Press **+** and **−** together to leave the menu.
>
> See BFT's [Merak board sheet](https://asiakas.kotisivukone.com/files/pena.com.kotisivukone.com/BTF_puomien_asennusohjeita/D812963_04903_01.pdf) and the Deimos Ultra BT A 400 / A 600 manual: [menus and error codes](https://manualslib.es/manual/53905/Bft-Deimos-Ultra-Bt-A-400.html?page=23), [parameters](https://manualslib.es/manual/53905/Bft-Deimos-Ultra-Bt-A-400.html?page=28), [logic](https://manualslib.es/manual/53905/Bft-Deimos-Ultra-Bt-A-400.html?page=29). The board is mains powered: have the cover opened by someone qualified.

For frame-level debugging, set `logger: level: VERY_VERBOSE`. The log then shows every `TX -> (...)` / `RX <- (...)` frame.

## What you get in Home Assistant

* **Cover `Gate`**: open, close, stop, set position. An intermediate position is reached by starting the move and sending *Stop* when the position matches. The target is dropped if the gate stops or reverses on the way, does not start within 10 s, or gets another command from this module. *Stop* also cancels the automatic close, so the gate stays at that position.
* **Buttons**: `Gate Start (Step-by-Step)`, `Gate Pedestrian`, `Gate 2nd Radio Channel`, `Gate Open`, `Gate Close`, `Gate Stop`, `Refresh Board Info`, `Read Alarm History`, `Restart`, `Safe Mode (OTA)`, `Factory Reset`.
  * *2nd radio channel* does whatever the second channel of your BFT remote is configured to do in the control board menu. If that channel has no function assigned, the board accepts the command and nothing happens.
  * *Factory Reset* resets the ESPHome module (Wi-Fi settings and stored state), not the gate control board.
* **Sensors**: `Gate Position`, `Gate State Code (FaseGate)`, `Error Code (CodErr)`, `Motor Phase`, `Motor Direction`, `Last Alarm Index`, `Last Alarm Error Code`, `Last Alarm Manoeuvre Count`, `Board ID Raw`, `Inputs Diag 1`, `Inputs Diag 2`, `Wi-Fi RSSI`, `Uptime`.
* **Text sensors**: `Gate Status`, `Control Board Firmware`, `Last Alarm` (for example `ER36: obstacle, movement reversed (manoeuvre 1234)`), `Alarm History` (filled in by *Read Alarm History*), IP address, SSID, MAC address.
* **Binary sensors**: `U-Link Connected`, `Gate Moving`, `Gate Error Active`, `Gate Photocell` (on while the beam is interrupted), `Gate Auto-Close Pending` (on while the gate stands open and the board's automatic-close timer runs), `Board Button`.
* **Web UI** on port 80. It can operate the gate, so remove it or add `auth:` if your network is not trusted.

### Low-level actions

These appear under *Developer tools → Actions*. They are named after the device name; the default is `bft-gate`.

| Action | Fields | What it does |
| :--- | :--- | :--- |
| `esphome.bft_gate_read_eeprom` | `address` (decimal, e.g. `840` = `0x0348`) | Reads 4 bytes of control board EEPROM and prints them to the log |
| `esphome.bft_gate_write_eeprom` | `address`, `value` | **Writes 1 byte** to the control board EEPROM |
| `esphome.bft_gate_send_raw_ulink` | `cmd` (0–127), `data_hex` (up to 4 bytes, e.g. `"05"`) | Sends a raw U-Link frame and prints the reply to the log |

## Component reference

### `bft_ulink`

```yaml
bft_ulink:
  id: bft_gate
  uart_id: ulink_uart
  board_address: 0x00        # U-Link address of the control board
  poll_interval: 500ms       # status + position polling
  diag_poll_interval: 1s     # diagnostic inputs (photocell); default 15s
  alarm_poll_interval: 15s   # check for a new entry in the alarm history
  response_timeout: 200ms
  force_dual_motor: false    # default: auto-detect from EEPROM 0x0760
  direction_from_gate_state: true  # opening/closing from the gate state code (see below)
```

With `direction_from_gate_state: true`, the opening/closing state comes from the control board's gate state code (`FaseGate`). It switches the moment a movement starts. The codes are only confirmed on a Merak 600. For codes the firmware does not know, it falls back to the motor direction bit and `open_dir_bit`. Set it to `false` to use only the motor direction bit.

### `cover` platform

| Option | Default | Description |
| :--- | :--- | :--- |
| `position_max` | `100` | Raw position value when fully open (1–254) |
| `open_dir_bit` | `0` | Value of the motor direction bit while opening. Used only when the gate state code gives no direction |
| `invert_position` | `false` | Use when the board reports 0 = open |
| `invert_direction` | `false` | Swaps opening and closing after `open_dir_bit` is applied (same condition) |

### `button` platform

`action:` is one of `start`, `stop`, `open`, `close`, `pedestrian`, `radio_2ch`, `refresh_info`, `refresh_alarms`.

### `sensor` / `binary_sensor` / `text_sensor` platforms

* `sensor`: `gate_state`, `error_code`, `motor_a_phase`, `motor_a_direction`, `motor_a_position`, `motor_b_phase`, `motor_b_direction`, `motor_b_position`, `last_alarm_index`, `last_alarm_code`, `last_alarm_manoeuvres`, `board_id`, `diag_1`, `diag_2`
* `binary_sensor`: `ulink_connected`, `moving`, `error_active`, `photocell` (needs a short `diag_poll_interval`, otherwise short interruptions are missed), `auto_close_pending` (from gate state code `6`)
* `text_sensor`: `board_firmware`, `gate_state_text`, `last_alarm_text`, `alarm_history`

The U-Link protocol itself is described in [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Known limitations

* **Gate state codes are board-specific.** The movement codes are confirmed only on a Merak 600 (see [docs/PROTOCOL.md](docs/PROTOCOL.md#gate-state-codes-fasegate)). If Home Assistant shows the wrong direction on another board, set `direction_from_gate_state: false`.
* **Position jumps are held back for 3 seconds.** At the end of every full close the tested board reports `98` or `99` for one to two seconds after `0`. A change of more than 20 between two polls is therefore published only if the new value lasts 3 seconds. With a long `poll_interval` a fast gate could move more than that between polls, and its position would then lag by 3 seconds.
* **Only *Open*, *Close* and *Stop* are retried** (up to 3 times) when the control board does not answer within `response_timeout`. *Start*, *Pedestrian* and *2nd radio channel* are sent once, because a repeated frame could stop or reverse the gate. If such a command gets lost, press the button again.
* **Error texts come from the Deimos Ultra BT manual.** Other boards may use other codes.
* **Large raw values.** `Board ID Raw` and `Inputs Diag 1/2` are published as numeric sensors. Values above 16 777 216 lose their lowest bits. The diagnostic inputs are only partly decoded, see [docs/PROTOCOL.md](docs/PROTOCOL.md).
* **Only tested on one board.** It has not been tested on other BFT control boards (Thalia, Libra, …). Command codes and EEPROM addresses may differ there.
* On ESPHome older than 2025.2, rename `actions:` / `action:` to `services:` / `service:` in the `api:` block.

## Restoring the stock firmware

```bash
esptool --port /dev/ttyUSB0 write_flash 0x0 bft-stock-backup.bin
```

## License

[MIT](LICENSE)
