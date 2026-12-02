# GapPER: ESP32-S3 OBD-II display (setup guide)

This guide takes a brand-new **Guition JC3248W535** (ESP32-S3 with a 3.5" touchscreen) to the setup we have working now:

- Custom MicroPython firmware: **LVGL 9.2.2 + MicroPython 1.25.0**, plus
  - **SPIBusFast**: the display driver this screen needs
  - **esp_can**: the ESP32-S3's built-in CAN controller, usable from Python
- A Python program (`main.py`) that shows a console on the screen, starts CAN and asks the car's ECU for RPM, speed, coolant and oil temperature over OBD-II.

**Working now (tested on our board):** firmware, display, `main.py`, CAN controller start-up.
**Not tested yet:** the CAN self-test with a jumper wire (step 7), and reading a real car, which needs the SN65HVD230 CAN transceiver (step 8). `build_firmware.sh` repeats the build steps we ran by hand, but the script itself hasn't been run end to end yet.

---

## Contents

1. [What you need](#1-what-you-need)
2. [Install the tools on your PC](#2-install-the-tools-on-your-pc-windows)
3. [Back up the board (optional but recommended)](#3-back-up-the-board-optional-but-recommended)
4. [Flash the GapPER firmware](#4-flash-the-gapper-firmware)
5. [Check the firmware](#5-check-the-firmware)
6. [Upload the project](#6-upload-the-project-with-micropico)
7. [CAN self-test (no car needed)](#7-can-self-test-no-car-needed)
8. [Connect to the car](#8-connect-to-the-car-sn65hvd230-transceiver)
9. [Troubleshooting](#9-troubleshooting)
10. [Rebuilding the firmware yourself](#10-rebuilding-the-firmware-yourself)
11. [Notes and known issues](#11-notes-and-known-issues)

## What's in this folder

```
gapper/
├── README.md                      ← this guide
├── firmware/
│   └── gapper_firmware_v2_can_spibusfast.bin   ← flash this to the board
├── project/                       ← everything that goes ON the board
│   ├── boot.py
│   ├── main.py                    ← the OBD-II program
│   ├── test_can.py                ← CAN self-test
│   └── lib/                       ← display + touch drivers and display config
│       ├── _axs15231b_init.py
│       ├── axs15231.py            ← touch driver
│       ├── axs15231b.py           ← display driver (uses SPIBusFast)
│       ├── lv_config.py           ← display/touch pins and setup
│       └── lv_config_90.py        ← same, rotated 90°
└── firmware_src/                  ← only needed to rebuild the firmware
    ├── build_firmware.sh
    ├── esp_can/                   ← the CAN module (C source)
    └── patches/
```

---

## 1. What you need

**Hardware**
- Guition **JC3248W535** board (ESP32-S3, 16 MB flash, 8 MB PSRAM, 320×480 AXS15231B display)
- USB-C **data** cable (not a charge-only cable)
- For the car (step 8):
  - **SN65HVD230** CAN transceiver module (3.3 V)
  - OBD-II male plug with bare wires
  - A cable that fits the board's small **P4** connector (4-pin, about 1.25 mm pitch)
  - A multimeter (to identify the OBD wires)

**Software (Windows)**
- Python 3 (from python.org)
- esptool (installed with pip in step 2)
- VS Code + the **MicroPico** extension

---

## 2. Install the tools on your PC (Windows)

1. **Python:** download from **python.org** and run the installer. On the first screen, **tick "Add python.exe to PATH"**.
2. Open **Command Prompt** and install esptool:
   ```
   py -m pip install esptool
   ```
   > On Windows, use **`py`** rather than `python`. If `python` opens the Microsoft Store instead, that's a Windows shortcut. `py` avoids it.
3. **VS Code:** install it, then install the **MicroPico** extension from the Extensions panel.

---

## 3. Back up the board (optional but recommended)

This saves everything currently on the board (firmware and files) so you can always go back.

1. Close VS Code / MicroPico so the port is free.
2. Put the board in **download mode**: **hold BOOT → press and release RST → release BOOT**. The screen goes blank, which is normal.
3. In **Device Manager → Ports (COM & LPT)**, find the board's port. In download mode it often shows as **"USB JTAG/serial debug unit"**, and the **COM number can differ** from normal mode (e.g. COM4 in download mode, COM5 normally).
4. Run, replacing `COM4` with your port:
   ```
   cd %USERPROFILE%\Desktop
   py -m esptool --port COM4 --baud 460800 read-flash 0 ALL board_backup.bin
   ```
   This takes 3–5 minutes and creates a 16 MB file.

To restore it later: `py -m esptool --chip esp32s3 --port COM4 write-flash 0x0 board_backup.bin`

---

## 4. Flash the GapPER firmware

> ⚠️ This **erases everything** on the board. Do step 3 first if you want to keep what's on it.

1. Download **`firmware/gapper_firmware_v2_can_spibusfast.bin`** from this folder to your **Desktop**.
2. Close VS Code / MicroPico.
3. Put the board in **download mode**: **hold BOOT → tap RST → release BOOT**.
4. Run (use your download-mode COM port):
   ```
   cd %USERPROFILE%\Desktop
   py -m esptool --chip esp32s3 --port COM4 --baud 460800 write-flash --erase-all 0x0 gapper_firmware_v2_can_spibusfast.bin
   ```
5. Wait for **"Hash of data verified"**, then press **RST**.

SHA-256 of the firmware file, to check your download:
`60a5dd8c8849fbc85160b67080a00c1c7beb1e7dfc26e6f3a96424d864274934`

---

## 5. Check the firmware

1. After RST the board shows up as **"USB Serial Device (COMx)"** in Device Manager. The screen stays blank, because no project files are on it yet.
2. In VS Code: **Ctrl + Shift + P → `MicroPico: Connect`**.
3. The terminal should show:
   ```
   LVGL (9.2.2) MicroPython (1.25.0) Binding compiled on ...; Generic ESP32S3 module with Octal-SPIRAM with ESP32S3
   ```
4. At the `>>>` prompt, **type** (don't paste, because MicroPico's terminal sometimes garbles pasted text):
   ```python
   from esp_can import CAN; print(CAN)
   ```
   Expected: `<class 'CAN'>`

---

## 6. Upload the project with MicroPico

1. Copy the **`project`** folder from this repo into your VS Code workspace. Rename it if you like; below it's called `gapper_project`.
2. Tell MicroPico to upload **only** that folder. In **`.vscode/settings.json`** add:
   ```json
   {
     "micropico.syncFolder": "gapper_project"
   }
   ```
   (Keep any settings already in the file, separated by commas.)
3. **Ctrl + Shift + P → `MicroPico: Upload project to board`**
4. Check the files arrived. Type at `>>>`:
   ```python
   import os; print(os.listdir(), os.listdir('lib'))
   ```
   Expected: `['boot.py', 'lib', 'main.py', 'test_can.py']` and the 5 lib files.
5. Press **RST** on the board. The screen should show (green text):
   ```
   Display ready. Starting OBD-II...
   Initialising CAN (TX=17, RX=18, 500000 bps)...
   No response from ECU. Ignition on?
   ```
   The last line repeats every 2 seconds. **That's correct** while nothing is connected to the car.

---

## 7. CAN self-test (no car needed)

This proves the CAN controller works, using only a jumper wire.

1. Connect **one wire between IO17 and IO18** on connector **P4**. That loops CAN TX straight back into RX.
2. Open **`test_can.py`** → **Ctrl + Shift + P → `MicroPico: Run file`**
3. Expected: `PASS: CAN controller works (5/5)`
4. **Remove the jumper wire** afterwards.

---

## 8. Connect to the car (SN65HVD230 transceiver)

### 8a. Identify the OBD-II wires

Wire colours on bare-wire OBD cables are **not standard**, and there are often duplicate colours, so use a multimeter in **continuity (beep)** mode. Hold the plug with the pins facing you and the wider row on top. On the plug, **pin 1 is top right**, and many plugs also have tiny moulded numbers.

```
  8   7   6   5   4   3   2   1      ← top row
   16  15  14  13  12  11  10  9     ← bottom row
```

| OBD pin | Signal | Use |
|---|---|---|
| **6** | CAN-High | → transceiver CANH |
| **14** | CAN-Low | → transceiver CANL |
| **5** | Signal ground | → GND |
| 4 | Chassis ground | optional extra GND |
| **16** | **+12 V battery, always live** | ⚠️ **Do not connect. Tape it off.** |

Check that pins 6 and 14 are **separate wires** (no beep between them). Trim or tape the bare ends of every unused wire.

> On our cable: pin 6 = green, pin 14 = green (two identical greens, so label them H and L), pin 5 = light green/turquoise, pin 16 = red. **Check your own cable. Don't trust these colours.**

### 8b. Wiring

| SN65HVD230 | Connects to |
|---|---|
| **3V3** | Board **P4 3V3** |
| **GND** | Board **P4 GND** and OBD **pin 5** |
| **CTX** (TX / D) | Board **P4 IO17** |
| **CRX** (RX / R) | Board **P4 IO18** |
| **CANH** | OBD **pin 6** |
| **CANL** | OBD **pin 14** |

- Use **P4** (IO17/IO18). **Don't** use the TX/RX pins on P1 (GPIO43/44): the ESP32 prints boot messages there, which would be sent onto the car's CAN bus at every power-up.
- If your SN65HVD230 module has a **120 Ω termination** jumper or resistor, **disable it** if you can. The car's bus is already terminated.

### 8c. In the car

1. Power the board from USB (laptop or car USB charger).
2. Plug in the OBD connector and switch the **ignition on**. The engine can be on or off.
3. Expected on screen: `Heartbeat OK: ECU is awake.` followed by `RPM: …`, `Speed: … km/h`, `Coolant: … C`.
4. If nothing answers, try `CAN_BAUD = 250000` in `main.py`, and double-check that CANH/CANL aren't swapped.

Only standard OBD-II requests (ID 0x7DF) are sent. Don't send other CAN frames on a car's bus.

---

## 9. Troubleshooting

| Problem | Fix |
|---|---|
| `Python was not found` | Use `py` instead of `python`, or reinstall Python with "Add to PATH" ticked |
| esptool: `No serial data received` / `Failed to connect` | Put the board in download mode (hold BOOT, tap RST, release BOOT) and use the **download-mode COM port** |
| `cannot open port COMx: Access is denied` | Another program has the port open: close the Arduino IDE Serial Monitor, Thonny, other VS Code windows, then unplug/replug |
| MicroPico: `Opening COM4: File not found` | It's trying the download-mode port. Press RST (board returns to its normal port) and reconnect. If it keeps happening, set **Settings → `micropico manual` → Manual Com Device** to the right port, or clear it |
| `SyntaxError: invalid syntax` on a line that looks right | MicroPico terminal paste glitch. Type the line by hand, all on one line |
| Screen only shows the first line, then nothing | Reconnect, press Ctrl+C, type `print("\n".join(log_buffer))` to see what `main.py` logged. MicroPico usually misses output printed right after a reset |
| `AttributeError: ... 'SPIBusFast'` | The board has standard firmware. Flash the GapPER firmware from step 4 |
| `ImportError: ... esp_can` | Same as above |
| Screen blank after flashing | Normal until the project files are uploaded (step 6) |

---

## 10. Rebuilding the firmware yourself

Only needed if you want to change the firmware. The ready-made `.bin` is in `firmware/`.

The build runs on **Linux or WSL** (Ubuntu on Windows):

```bash
sudo apt install git python3 python3-venv cmake ninja-build build-essential
cd gapper/firmware_src
./build_firmware.sh ~/gapper-fw-build
```

What the script does:
1. Clones **lvgl_micropython** and checks out commit `d271655` (16 June 2025): LVGL 9.2.2, MicroPython 1.25.0, ESP-IDF 5.4.
2. Adds **SPIBusFast** from lvgl_micropython pull request #451 (commit `d0c8fbb`, by vostraga).
3. Pins Espressif's **tinyusb** component to `~0.17.0`. Newer versions break MicroPython 1.25's USB driver (`CFG_TUD_CDC_EP_BUFSIZE undeclared`).
4. Builds with the **esp_can** module:
   `make.py esp32 BOARD=ESP32_GENERIC_S3 BOARD_VARIANT=SPIRAM_OCT --flash-size=16 USER_C_MODULE=.../esp_can/micropython.cmake`

The build needs internet access to **github.com**, **dl.espressif.com**, **components.espressif.com** and **components-file.espressif.com**. The first build downloads the ESP-IDF toolchain (several GB) and takes 20–40 minutes. A "partition too small → Resizing Partition → Running build again" message is normal.

### esp_can API (quick reference)

```python
from esp_can import CAN

can = CAN(0, tx=17, rx=18, baudrate=500000, mode=CAN.NORMAL,
          filter=(0x7E8, 0x7F8))   # optional: only accept IDs 0x7E8..0x7EF

can.send(0x7DF, b'\x02\x01\x0c\x55\x55\x55\x55\x55')   # (id, data, extended=False, timeout=100)
msg = can.recv(100)      # wait up to 100 ms -> (id, data, rtr, ext) or None
can.any()                # number of messages waiting
can.state()              # CAN.STOPPED / RUNNING / BUS_OFF / RECOVERING
can.info()               # dict: error counters, queue levels
can.restart()            # recover from BUS_OFF
can.deinit()
```

Modes: `CAN.NORMAL`, `CAN.LISTEN_ONLY` (never transmits), `CAN.NO_ACK` (self-test).
Baud rates: 25k, 50k, 100k, 125k, 250k, 500k, 800k, 1M.

---

## 11. Notes and known issues

- **The firmware build is ours, not official.** It combines lvgl_micropython, the SPIBusFast pull request and our esp_can module.
- **`lv.TEXTAREA_CURSOR.LAST` doesn't exist** in this LVGL version. `main.py` uses `set_cursor_pos(0x7FFF)` instead.
- **Don't call `lv.refr_now()`** with SPIBusFast. It can hang waiting for the display.
- `lv_config.py` uses **pin 8 for both display DC and touch SCL**. It works, but tidy this up before relying on touch.
- `lv_config.py` creates the touch controller **twice** (`touch` and `indev`). It's harmless but wasteful.
- Users have reported **crashes when scrolling with touch** on this board with SPIBusFast (lvgl_micropython issue #519). Keep an eye on it when building the touch UI.
- **0–60 timing from OBD speed** is limited to whole km/h at about 10–20 updates per second. A GPS module is planned for better accuracy.
- MicroPico's soft reset doesn't always run `main.py`. Press the **RST** button instead.
