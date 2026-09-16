In order for you to be able to flash the .bin file onto your ESP32, run CMD or whatever you use as administrator, go to the folder where the .bin file is installed and paste this command python -m esptool --port COM3 --baud 460800 write_flash -z 0x0 ESP32_GENERIC-20260824-v1.29.0.bin
If you get an error saying this: "'pip' is not recognized as an internal or external command, operable program or batch file." Then run this command: python -m pip install esptool
If you want to erase the flash and what was on the ESP32 use this command: python -m esptool --port COM3 erase_flash   
