In order for you to be able to flash the .bin file onto your ESP32, run CMD or whatever you use as administrator, go to the folder where the .bin file is installed and paste this command python -m esptool --port COM3 --baud 460800 write_flash -z 0x0 ESP32_GENERIC-20260824-v1.29.0.bin
If you get an error saying this: "'pip' is not recognized as an internal or external command, operable program or batch file." Then run this command: python -m pip install esptool
If you want to erase the flash and what was on the ESP32 use this command: python -m esptool --port COM3 erase_flash   

## GapPER (ESP32-S3 OBD-II display)

See [gapper/README.md](gapper/README.md) for the JC3248W535 (ESP32-S3) setup guide, firmware and project files. The files above in this folder are for the older CYD (ESP32) board.
