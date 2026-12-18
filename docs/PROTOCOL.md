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

The *2nd radio channel* action does whatever the control board's second radio channel is configured to do (often pedestrian opening or an auxiliary output). That setting lives in the control board menu.

### Status (`cmd 0x08`)

| Payload byte | Bits | Field |
| :--- | :--- | :--- |
| 0 | bit 7 | `DirMotB`: motor B direction |
| 0 | bits 0–6 | `FaseMotB`: motor B phase (0 = stopped) |
| 1 | bit 7 | `DirMotA`: motor A direction |
| 1 | bits 0–6 | `FaseMotA`: motor A phase (0 = stopped) |
| 2 | all | `FaseGate`: gate state code |
| 3 | all | `CodErr`: current error code (0 = no error) |

Observed on a Merak 600 (v3.14), single motor:

* Motor A position runs from `0` (fully closed) to `100` (fully open).
* `DirMotA` is `0` while opening and `1` while closing. In the cover platform this is `open_dir_bit: 0`.
* `DirMotA` seems to change about one poll (≈0.5 s) after the motor starts. Until then the previous direction is still reported.
* At the very end of a full close, the motor A position was once read as `98` for a single poll, then `0`. Raw positions up to `101` are reported at the fully open end.

### Gate state codes (`FaseGate`)

Values seen on a Merak 600 (v3.14). The names are interpretations from the observed sequences, not BFT terminology.

| Code | Observed meaning |
| :--- | :--- |
| `0` | Closed, idle |
| `1` | Command received (seen briefly before `2`) |
| `2` | About to open (≈0.5 s, likely the pre-flash before the motor starts) |
| `5` | Opening |
| `6` | Stopped open: fully open or at the pedestrian width. The automatic-close timer runs here |
| `8` | Close command received while open (seen once, before `9`) |
| `9` | About to close (≈0.5 s pre-flash) |
| `12` | Closing |

Typical sequences:

* Open (full or pedestrian): `0 → 2 → 5 → 6`
* Automatic close: `6 → 9 → 12 → 0`
* Close on command: `6 → 8 → 9 → 12 → 0`

Unlike `DirMotA`, `FaseGate` switches to `5` / `12` as soon as the movement starts. Codes for a stop mid-way, obstacle reversal and error states have not been recorded yet.

## EEPROM addresses

| Address | Size | Content |
| :--- | :--- | :--- |
| `0x0348` | 16 bytes | Control board firmware string in ASCII, terminated by `^` (for example `Merak 600 v3.14`) |
| `0x0387` | 1 byte | Index (0–29) of the most recent alarm-history entry |
| `0x0388` | 30 × 4 bytes | Alarm history. Each entry: byte 0 = error code, bytes 1–3 = manoeuvre counter (24-bit, big-endian) |
| `0x0760` | 1 byte | Motor count: `1` or `0xFF` = single motor, `2` = two motors |

Writing to the control board EEPROM changes the board's own configuration. Only do it if you know what the address holds.
