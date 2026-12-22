# BFT U-Link protocol (as used by the B-Eba Wi-Fi EVO module)

These notes describe the subset of U-Link that the `bft_ulink` component uses. They come from studying how the stock BebaEvo v5.0.3 firmware talks to the control board, and were checked against a Merak 600 (v3.14) control board. They are not official BFT documentation. Commands and EEPROM addresses may differ on other control boards or firmware versions.

## Physical layer

| Parameter | Value |
| :--- | :--- |
| UART | ESP32 UART1, TX = GPIO5, RX = GPIO18 |
| Settings | 38400 baud, 8 data bits, no parity, 1 stop bit, no flow control |
| Roles | The module is the master; the control board only answers requests |

Only one request is outstanding at a time. The component waits up to `response_timeout` (200 ms by default) for an answer.

## Framing

Every frame is sent as ASCII: `(`, the frame bytes as upper-case hex, then `)`.

```
( HH HH HH ... HH )      without the spaces
```

### Request

| Byte | Content |
| :--- | :--- |
| 0 | `0x80 | cmd` |
| 1 | Board address (`0x00` for the main control board) |
| 2 … 5 | 0 to 4 data bytes, depending on the command |
| last | Checksum: the sum of all previous bytes, modulo 256 |

Example, *gate action: stop*: bytes `83 00 01`, checksum `0x83 + 0x00 + 0x01 = 0x84`, so the wire frame is `(83000184)`.

### Response

| Byte | Content |
| :--- | :--- |
| 0 | Status / header byte |
| 1 | Board address; it must match the request |
| 2 … n-2 | Payload, up to 4 bytes |
| last | Checksum, computed the same way as for a request |

If `(byte0 & 0xBF) == 0xA0`, the control board is busy. The request is then repeated, up to 3 times. A response whose checksum or address does not match is dropped. After 5 consecutive failed requests the link is reported as down (`U-Link Connected` = off), which is the same threshold the stock firmware uses.

## Commands

| cmd | Name | Request data | Response payload |
| :--- | :--- | :--- | :--- |
| `0x01` | EEPROM read | `00 AH AL 04` (AH/AL = address high/low byte) | 4 bytes starting at the address |
| `0x02` | EEPROM write | `00 AH AL VV` (VV = byte to write) | acknowledgement |
| `0x03` | Gate action | 1 byte, see *Gate actions* | acknowledgement |
| `0x04` | Motor B position | none | byte 0 = position |
| `0x05` | Motor A position | none | byte 0 = position |
| `0x06` | Inputs / diagnostics 1 | none | 4 bytes, meaning not decoded yet |
| `0x07` | Inputs / diagnostics 2 | none | 4 bytes, meaning not decoded yet |
| `0x08` | Gate status | none | see *Status* |
| `0x10` | Board ID | none | 4 bytes |
| `0x14` | Bootloader | — | Seen in the stock firmware but never sent by this component. Do not send it. |

### Gate actions (`cmd 0x03`)

| Code | Action | Wire frame |
| :--- | :--- | :--- |
| `0x01` | Stop | `(83000184)` |
| `0x02` | Start (step-by-step, like the first remote channel) | `(83000285)` |
| `0x04` | Pedestrian (partial opening) | `(83000487)` |
| `0x05` | Open | `(83000588)` |
| `0x06` | Close | `(83000689)` |
| `0x07` | 2nd radio channel | `(8300078A)` |

The *2nd radio channel* action does whatever the control board's second radio channel is configured to do (often pedestrian opening or an auxiliary output). That setting lives in the control board menu. On the tested Merak 600 the board answered `0x07` with an ACK (`00 00 00 00`, about 27 ms) and nothing changed: no movement, no `FaseGate` change, no change in the diagnostic inputs.

### Status (`cmd 0x08`)

| Payload byte | Bits | Field |
| :--- | :--- | :--- |
| 0 | bit 7 | `DirMotB`: motor B direction |
| 0 | bits 0–6 | `FaseMotB`: motor B phase (0 = stopped) |
| 1 | bit 7 | `DirMotA`: motor A direction |
| 1 | bits 0–6 | `FaseMotA`: motor A phase (0 = stopped) |
| 2 | all | `FaseGate`: gate state code |
| 3 | all | `CodErr`: current error code (0 = no error). Probably the same codes as in the [alarm history](#error-codes); no active error has been seen yet |

Observed on a Merak 600 (v3.14), single motor:

* Motor A position runs from `0` (fully closed) to `100` (fully open); raw values up to `101` appear at the open end.
* `DirMotA` is `0` while opening and `1` while closing (`open_dir_bit: 0`).
* `DirMotA` only changes once the motor actually turns. During the pre-flash before a start (motor phase `51`–`54`/`60`) it still shows the previous direction. `FaseGate` changes at once, so the component takes the direction from `FaseGate` (`direction_from_gate_state: true`, the default) and uses `DirMotA` only for codes it does not know.
* At the end of a full close the position is read as `98` or `99` for one to two seconds after `0` (seen at the end of every full close since 2026-12-20). The component publishes a jump of more than 20 only after it has lasted 3 seconds.

### Gate state codes (`FaseGate`)

Values seen on a Merak 600 (v3.14). The names are interpretations of the observed sequences, not BFT terminology.

| Code | Observed meaning |
| :--- | :--- |
| `0` | Stopped, automatic close **not** pending: closed, or stopped by *Stop* anywhere (also when fully open) |
| `1` | Start command received; also seen when reversing from closing to opening |
| `2` | Pre-flash before opening (≈0.5 s, motor not turning yet) |
| `5` | Opening |
| `6` | Stopped with the automatic-close timer running: fully open, at the pedestrian width, or stopped by *Start* (step-by-step) |
| `8` | Close command received while stopped |
| `9` | Pre-flash before closing (≈0.5 s) |
| `11` | Seen once, for one poll between `6` and `12` at an automatic close |
| `12` | Closing |

Sequences seen:

| Situation | `FaseGate` |
| :--- | :--- |
| Open (full or pedestrian) from closed | `0 → (1) → 2 → 5 → 6` |
| Close on command | `6`/`0` `→ 8 → 9 → 12 → 0` |
| Automatic close | `6 → 9 → 12 → 0` |
| *Stop* while moving | `5`/`12` `→ 0` (the automatic close is not started) |
| *Close* while opening | `5 → 12`: immediate reversal, no pre-flash |
| *Open* while closing | `12 → 1 → 5`: the motor stops completely for one poll, then restarts |
| Photocell interrupted while closing | `12 → 5 → 6`: immediate reversal to fully open; `CodErr` stays `0` |
| *Start* pressed three times (the radio remote's button does the same) | `0 → 1 → 2 → 5` (open), `→ 6` (stop), `→ 8 → 9 → 12 → 0` (close) |

The delay of the automatic close is a setting of the control board (TCA), not part of the protocol. The timer runs after a full opening, a pedestrian opening and a photocell reversal. Interrupting the photocell while the gate is open restarts it. *Stop* cancels it; a stop caused by *Start* does not (`FaseGate` stays `6`).

### Motor phase (`FaseMotA`)

| Value | Observed meaning |
| :--- | :--- |
| `0` | Idle |
| `51`–`54`, `60` | Pre-flash before a start; the motor is not turning yet |
| `1` | Seen once, for one poll right before `2` |
| `2` | Accelerating (≈1 s) |
| `3` | Running |
| `20` | Braking: after *Stop*, before a reversal, at both ends |
| `21` | Stopping at an end position (seen a few times, mostly at the closed end) |

### Diagnostic inputs (`cmd 0x06` / `0x07`)

Partly decoded. Values seen on a Merak 600 (v3.14):

| State | `cmd 0x06` | `cmd 0x07` |
| :--- | :--- | :--- |
| Closed | `01 00 01 80` | `00 00 00 00` |
| Moving | `01 00 00 80` | `03 00 00 00` |
| Open, automatic close pending | `01 00 04 80` | `02 00 00 00` |
| Open after *Stop* | `01 00 04 80` | `00 00 00 00` |

Bits of the `cmd 0x06` reply, read as a big-endian 32-bit value:

| Bit | Observed meaning |
| :--- | :--- |
| `0x10000000` | Photocell beam interrupted. Confirmed by interrupting the beam with the gate closed and moving |
| `0x01000000` | Normally set, cleared while a relay contact wired to the board's command input is closed. Seen in 10 of 13 openings by a 0.5 s relay pulse (a 1 s poll can miss a pulse that short). Not seen when opening over U-Link, nor for three 2 s presses of the radio remote (open, stop, close), so it seems to show the wired input only |
| `0x00000400` | Fully open |
| `0x00000100` | Fully closed |
| `0x00000080` | Always set so far. Not identified |

Byte 0 of `cmd 0x07` follows the movement and the automatic close: `03` while moving, `02` while the automatic close is pending.

## EEPROM addresses

| Address | Size | Content |
| :--- | :--- | :--- |
| `0x0348` | 16 bytes | Control board firmware string in ASCII, terminated by `^` (for example `Merak 600 v3.14`) |
| `0x0387` | 1 byte | Index (0–29) of the most recent alarm-history entry |
| `0x0388` | 30 × 4 bytes | Alarm history. Each entry: byte 0 = error code, bytes 1–3 = manoeuvre counter (24-bit, big-endian) |
| `0x0710` | 1 byte | Automatic-close delay (TCA) in seconds |
| `0x0760` | 1 byte | Motor count: `1` or `0xFF` = single motor, `2` = two motors |

The tested board answers reads from `0x0000` to `0x07FF` (2 KB) and does not answer above that. The rows from `0x0700` to `0x07F0` are 16 bytes long, and the last byte of each is the XOR of the 15 bytes before it. The `EEPROM write` command writes a single byte, so a changed setting would also need a new checksum. This has not been tried: use the buttons on the board to change settings.

Writing to the control board EEPROM changes the board's own configuration. Only do it if you know what the address holds. A full dump also contains the board's password, so do not publish one.

## Error codes

The error code in the alarm history is the hexadecimal number that the board shows as `ERxx`. The meanings are from the BFT Deimos Ultra BT A 400 / A 600 manual. `0x35`–`0x38` and `0xF1` were seen on the tested board.

| Code | Meaning |
| :--- | :--- |
| `0x01` | Photocell test failed |
| `0x02` | Safety edge test failed |
| `0x03` / `0x04` | Opening / closing photocell test failed |
| `0x05` | Safety edge test failed on the slave motor |
| `0x06` | 8k2 safety edge test failed |
| `0x1x` | Board hardware test error |
| `0x3x` | Movement reversed because of an obstacle (Amperostop) |
| `0x4x` | Thermal cutout |
| `0x5x` | Communication error with remote devices |
| `0x7x` | Internal supervision error |
| `0xFx` | Limit switch error |
