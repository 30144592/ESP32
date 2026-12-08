# ESP32 Firmware & Flashing Guide

> **Note:** The files in this root directory are for the older **CYD (ESP32)** board. If you are looking for the **JC3248W535 (ESP32-S3)** OBD-II display project, see the [GapPER section](#gapper-esp32-s3-obd-ii-display) below.

---

## Prerequisites

* **Python 3** installed and added to your system PATH.
* **`esptool`** installed via Python. If you do not already have it installed, run:

```bash
python -m pip install esptool
```

---

## Flashing the Firmware (CYD / ESP32)

1. Open **Command Prompt** (or your preferred terminal) as an **Administrator**.
2. Navigate to the directory containing the `.bin` firmware file:
   ```bash
   cd path\to\your\firmware\folder
   ```
3. *(Optional)* Erase the existing flash memory on the ESP32 before writing the new firmware:
   ```bash
   python -m esptool --port COM3 erase_flash
   ```
4. Flash the firmware `.bin` file onto the board:
   ```bash
   python -m esptool --port COM3 --baud 460800 write_flash -z 0x0 ESP32_GENERIC-20260824-v1.29.0.bin
   ```

*(Replace `COM3` with the actual COM port assigned to your ESP32 in Device Manager if it differs.)*

---

## Troubleshooting

* **`'pip' is not recognized as an internal or external command...`**  
  Use Python's module flag to invoke `pip` directly instead:
  ```bash
  python -m pip install esptool
  ```

---

## GapPER (ESP32-S3 OBD-II Display)

For the **JC3248W535 (ESP32-S3)** setup guide, firmware, and project files, please see [gapper/README.md](gapper/README.md).