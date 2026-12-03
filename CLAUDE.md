# EC200U-CN (KTRON KSTM2365) ↔ Arduino UNO — Project Brief for Claude Code

This file gives Claude Code (VS Code) what it needs about this folder: the hardware, the pinout, the firmware, and how to draw the schematic with the **PCB SimStudio MCP**.

Confidence tags: **[Certain]** = from a datasheet or the vendor page · **[Likely]** = inferred, still to be checked on the bench · **[Guessing]** = unverified, check before relying on it.

---

## 1. Folder layout

```
D:\My_Workspace\EC200U\
├── CLAUDE.md                     ← this file
├── EC200U_UNO\
│   └── EC200U_UNO.ino            ← Arduino sketch (Arduino requires folder name = sketch name)
├── Docs\
│   ├── Quectel_EC200U_Series_Hardware_Design_V1.2.pdf
│   ├── Quectel_EC200UEG800GEG91xUEG915G_Series_AT_Commands_Manual_V1.2.pdf
│   └── EC200U-GNSS-MANUAL.pdf
└── Schematic\                    ← SimStudio output goes here (create if missing)
```

---

## 2. Hardware

| Item | Part | Notes |
|---|---|---|
| Host MCU | Arduino UNO R3 (ATmega328P, 5 V, 16 MHz) | Hardware Serial (D0/D1) is kept for USB debugging |
| LTE/GNSS | **KTRON KSTM2365** EC200U-CN 4G LTE + 2G + GNSS dev board | Has an onboard UART level shifter and an onboard MIC29302WU LDO |
| Board power | External 5–12 V DC, **≥ 2 A** adapter | The UNO 5V pin **cannot** supply this. USB-C on the board is data only and does not power it. **[Certain]** |
| Antennas | LTE antenna on U.FL; GNSS antenna (check whether the board has a second connector) | No GNSS fix without a GNSS antenna and a view of the sky |
| SIM | Nano SIM, data-enabled | |

### Electrical facts (from the Quectel Hardware Design V1.2)
- Bare module UART is **1.8 V** (VIH max 2.0 V). On the KTRON board, the level shifter changes the header RX/TX to the voltage on the **VDD** pin. **[Certain]**
- Module VBAT is 3.3–4.3 V (3.8 V nominal), and VBAT_RF bursts reach 2 A. The board's LDO provides this from VCC. **[Certain]**
- PWRKEY must be low for ≥ 2 s to turn the module on, and the UART is active about 4 s after that. **[Certain]**
- Main UART factory baud rate is 115200. The sketch changes it to 9600 with `AT+IPR=9600;&W`. **[Certain]**

---

## 3. Board pinout (KTRON KSTM2365)

### J1 — left header (control/UART), listed from top to bottom as printed
| # | Label | Function | Connect to |
|---|---|---|---|
| 1 | STA | Module STATUS output | NC (optional: UNO input, only if it is shifted) |
| 2 | NET | Network status LED drive | NC |
| 3 | DTR | Sleep control (low = wake) | NC (has an internal pull-up; the module stays awake) |
| 4 | RI | Ring indicator | NC (optional: UNO D2 as an interrupt) |
| 5 | **VDD** | **Logic reference voltage for the level shifter** | **UNO 5V** |
| 6 | **GND** | Ground | **UNO GND** |
| 7 | **RX** | UART input to the board | **UNO D11** (SoftSerial TX) **[Certain: bench-verified 2026-12-03]** |
| 8 | **TX** | UART output from the board | **UNO D10** (SoftSerial RX) **[Certain: bench-verified 2026-12-03]** |
| 9 | RST | Module reset | NC |
| 10 | PWR | Power key | NC. The board powers on by itself (NET LED blinks once VCC is applied). **[Certain: bench-verified 2026-12-03]** |

### J2 — right header, listed from top to bottom as printed
| Label | Function | Connect to |
|---|---|---|
| CLK, CS, MOSI, MISO | SPI (**must stay NC on GNSS variants** per HW Design §3.11) | NC |
| M-, M+ | Microphone | NC |
| S-, S+ | Speaker | NC |
| SCL, SDA | I2C | NC |
| **GND** | Power ground | Adapter − , common with UNO GND |
| **VCC** | Board power input, 5–12 V / 2 A | Adapter + |

> RX/TX was bench-verified on 2026-12-03 as UNO D11 → J1.RX and J1.TX → UNO D10. If the wiring is ever redone and `AT` gets no reply, swap D10/D11 first.

---

## 4. Netlist (what the schematic must show)

| Net | Nodes |
|---|---|
| `+VIN_5V-12V` | DC jack/adapter (+) → KTRON J2.VCC |
| `GND` | Adapter (−), KTRON J2.GND, KTRON J1.GND, UNO GND |
| `+5V_LOGIC` | UNO 5V → KTRON J1.VDD |
| `UNO_TX_TO_MODEM` | UNO D11 → KTRON J1.RX |
| `MODEM_TX_TO_UNO` | KTRON J1.TX → UNO D10 |
| `RI_IRQ` (optional, DNP) | KTRON J1.RI → UNO D2 |
| Antenna | LTE ANT → U.FL; GNSS ANT → GNSS connector |

Add a bulk capacitor (470–1000 µF / 25 V electrolytic) across `+VIN` and `GND` at the board input. This is recommended, not required.

---

## 5. Firmware — `EC200U_UNO/EC200U_UNO.ino`

### Pins used
| Define | Pin | Purpose |
|---|---|---|
| `PIN_MODEM_RX` | D10 | SoftwareSerial RX ← board J1.TX |
| `PIN_MODEM_TX` | D11 | SoftwareSerial TX → board J1.RX |

No PWRKEY pin: the board powers on by itself.

### Behaviour
1. `Serial` at 115200 goes to the PC (Serial Monitor, line ending "Both NL & CR").
2. Waits 6 s for the module UART to come up, then `lockBaudTo9600()`: tries 9600. If there is no reply, it sends `AT+IPR=9600;&W` at 115200 without waiting for a response (SoftwareSerial **TX** is reliable at 115200; **RX** is not), then switches to 9600.
3. `setupModem()`: `ATE0`, `AT+IFC=0,0` (no RTS/CTS), `AT+QURCCFG="urcport","uart1"`, `ATI`, `AT+CPIN?`, `AT+CSQ`, `AT+CREG?`, `AT+QGPSCFG="outport","none"`, `AT+QGPS=1`.
4. `setupData()`: APN `airtelgprs.com` (Airtel SIM), HTTP over SSL context 1 with SNI on and no certificate check.
5. `loop()`: Serial Monitor input is buffered **one line at a time** and sent to the modem as a whole. Passing bytes straight through loses characters because SoftwareSerial TX blocks interrupts. Typing `LOG` uploads a row immediately.
6. Every 60 s, `logOnce()` reads GNSS, CSQ and CREG, then sends an HTTPS GET to the Google Apps Script web app ([GoogleSheet/Code.gs](GoogleSheet/Code.gs)) with `lat, lon, csq, creg, up`. `+QHTTPGET: 0,200` means the row was written (bench-verified 2026-12-03). A wrong key also gives 200, so if rows are missing, check the body with `AT+QHTTPREAD=80`: `OK` or `DENIED`. After 3 failures in a row, it runs modem setup again. On `505` it turns GNSS back on.
7. The web-app URL and key are in `EC200U_UNO/secrets.h`, which is git-ignored. Copy `secrets.example.h` to create it. The committed `Code.gs` has a placeholder `SECRET`; the deployed Apps Script holds the real one. Logging is skipped while `SHEET_URL` still contains `PASTE_`.

### Expected responses and errors
| Response | Meaning |
|---|---|
| `+CME ERROR: 516` | GNSS not fixed yet (normal for the first 30–60 s outdoors) |
| `+CME ERROR: 504` after `AT+QGPS=1` | GNSS already on, which is harmless |
| `+CME ERROR: 505` | GNSS session not active; send `AT+QGPS=1` |
| `+CPIN: READY` | SIM OK |
| `+CME ERROR: 10` after `AT+CPIN?` | SIM not inserted / not detected |
| `+CREG: 0,2` | Searching for a network, not registered yet |
| `+CREG: 0,1` or `0,5` | Registered (home / roaming) |

### Code notes for Claude Code
- [x] Header comment updated to the KTRON wiring (2026-12-03).
- [x] PWRKEY code removed: the board powers on by itself (2026-12-03).
- Don't change the baud logic, and don't use `String`-heavy parsing in new code. The UNO has only 2 KB of RAM. Prefer `char` buffers if more features are added.

### Build
- Arduino IDE 2.x or `arduino-cli compile --fqbn arduino:avr:uno EC200U_UNO`
- Board: Arduino UNO; no extra libraries (SoftwareSerial is built in).

---

## 6. Draw the schematic with the PCB SimStudio MCP

**Task for Claude Code:** use the **PCB SimStudio MCP** server to create a schematic of the netlist in §4, and save it under `Schematic\`.

Steps:
1. **Discover the tools first.** List the SimStudio MCP tools and read their schemas. Don't assume tool names. If the server isn't connected in this VS Code session, stop and tell the user instead of hand-writing a KiCad file.
2. Create a new project/sheet named `EC200U_UNO_Interface` in `D:\My_Workspace\EC200U\Schematic\`.
3. Place these symbols. Use library parts if they exist; otherwise make generic connectors with the pin names exactly as below.
   - **U1 — Arduino UNO R3**: use pins `5V`, `GND`, `D2`, `D10`, `D11`. Use the full UNO symbol if the library has one, else a 1×5 connector with those names.
   - **J1 — KTRON EC200U board, control header**: 1×10, pins `STA, NET, DTR, RI, VDD, GND, RX, TX, RST, PWR` (in that order).
   - **J2 — KTRON EC200U board, power header**: 1×2, pins `VCC, GND`. Show only these two; mark the SPI/I2C/audio pins as not used in a note.
   - **J3 — DC input**: barrel jack or 2-pin terminal block, `+VIN` / `GND`, labelled "5–12 V, ≥2 A".
   - **C1 — 1000 µF / 25 V** electrolytic across `+VIN` and `GND`.
   - **Antenna note**: text block saying "LTE ANT → U.FL; GNSS ANT required for fix".
4. Wire the nets exactly as in the §4 table, and use net labels with those names. Mark `RI_IRQ` as **DNP/optional** with a dashed wire or a "DNP" note.
5. Add **no-connect flags** on J1 `STA, NET, DTR, RST, PWR` (and `RI` if the optional `RI_IRQ` net is left out).
6. Add a title block: *"EC200U-CN (KTRON KSTM2365) ↔ Arduino UNO — UART + GNSS"*, author Prabha, today's date, Rev A.
7. Run **ERC** through SimStudio and fix any errors. Expected warnings: power-input pins with no driver on `+VIN`/`+5V_LOGIC`; add PWR_FLAG symbols to clear them.
8. Export a **PDF and a PNG** of the sheet into `Schematic\`, then report the ERC result and the file paths.

Rules:
- Don't add a level shifter or a buck regulator. Both are **already on the KTRON board**. They were only needed for the bare-module design.
- Don't power the board from UNO 5V.
- Keep the pin names identical to the board's silkscreen so the schematic matches the hardware.

---

## 7. Bring-up checklist
1. Power the KTRON board from VIN alone and watch the NET LED (this tells you whether it auto-powers on).
2. Connect USB-C to the PC, open the Quectel USB AT port, send `AT` and check that you get `OK`. This proves the module works without the UNO.
3. Wire the UNO per §4, upload the sketch, open Serial Monitor at 115200.
4. If there's no reply: swap D10/D11 → check VDD = 5 V → check common GND → check that the adapter keeps ≥ 5 V while transmitting.
5. Take it outdoors with the GNSS antenna, and wait 30–60 s for `LAT=… LON=…`.
