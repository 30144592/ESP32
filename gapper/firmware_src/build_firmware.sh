#!/usr/bin/env bash
# Rebuilds the GapPER firmware for the Guition JC3248W535 (ESP32-S3, 16 MB flash, 8 MB octal PSRAM).
#
# Result: LVGL 9.2.2 + MicroPython 1.25.0 + SPIBusFast display bus + esp_can (built-in CAN / TWAI).
#
# Runs on Linux or WSL (Ubuntu). Needs: git, python3, cmake, ninja-build, build-essential.
# The first build downloads the ESP-IDF toolchain (a few GB) and takes 20-40 minutes.
#
# Usage:  ./build_firmware.sh [work_dir]
# Output: <work_dir>/lvgl_micropython/build/lvgl_micropy_ESP32_GENERIC_S3-SPIRAM_OCT-16.bin

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$HOME/gapper-fw-build}"

# lvgl_micropython commit from 2025-06-16: LVGL 9.2.2, MicroPython 1.25.0, ESP-IDF 5.4
BASE_COMMIT=d271655169cd6722002776246498e887774db67a
# SPIBusFast feature (lvgl_micropython pull request #451, by vostraga)
SPIBUSFAST_COMMIT=d0c8fbb93079f75da316e2135dc16f02d52ab00c

mkdir -p "$WORK"
cd "$WORK"

if [ ! -d lvgl_micropython ]; then
    git clone https://github.com/lvgl-micropython/lvgl_micropython
fi
cd lvgl_micropython

git fetch origin pull/451/head:pr451
git checkout "$BASE_COMMIT"

# Add the SPIBusFast display bus (needed by lib/axs15231b.py and lib/lv_config.py)
git cherry-pick -n "$SPIBUSFAST_COMMIT"

# Pin tinyusb: newer releases break the USB driver of MicroPython 1.25
git submodule update --init --depth 1 lib/micropython
(cd lib/micropython && git apply "$HERE/patches/micropython-pin-tinyusb.patch")

python3 make.py esp32 \
    BOARD=ESP32_GENERIC_S3 \
    BOARD_VARIANT=SPIRAM_OCT \
    --flash-size=16 \
    USER_C_MODULE="$HERE/esp_can/micropython.cmake"

echo
echo "Firmware: $WORK/lvgl_micropython/build/lvgl_micropy_ESP32_GENERIC_S3-SPIRAM_OCT-16.bin"
