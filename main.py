from machine import Pin, SPI
from time import sleep
from ili9341 import Display, color565
from xglcd_font import XglcdFont

display_spi = SPI(1, baudrate=60000000, sck=Pin(14), mosi=Pin(13))
display = Display(display_spi, dc=Pin(2), cs=Pin(15),
                  width=320, height=240, rotation=90)

backlight = Pin(21, Pin.OUT)
backlight.on()

red = Pin(4, Pin.OUT)

white = color565(255, 255, 255)
black = color565(0, 0, 0)

display.clear(black)
display.draw_text8x8(60, 110, "Hello CYD!", white, black, 0)

while True:
    red.value(not red.value())
    sleep(0.5)   