import io
import sys
import time
import lv_config
import lvgl as lv
import task_handler

# --- 1. INITIALISE LVGL DISPLAY VIA lv_config ---
WIDTH = lv_config.WIDTH
HEIGHT = lv_config.HEIGHT
th = task_handler.TaskHandler()

# --- 2. BUILD ON-SCREEN CLI CONSOLE ---
scr = lv.screen_active()
scr.set_style_bg_color(lv.color_hex(0x000000), 0)

console = lv.textarea(scr)
console.set_size(WIDTH, HEIGHT)
console.align(lv.ALIGN.TOP_LEFT, 0, 0)
console.set_style_bg_color(lv.color_hex(0x000000), 0)
console.set_style_text_color(lv.color_hex(0x00FF00), 0)  # Green terminal text
console.set_style_border_width(0, 0)
console.set_text("")

log_buffer = []
MAX_LINES = 24


def console_log(msg):
    print(msg)  # Mirrors to USB serial if connected
    for line in str(msg).split("\n"):
        log_buffer.append(line)
    if len(log_buffer) > MAX_LINES:
        del log_buffer[:-MAX_LINES]
    console.set_text("\n".join(log_buffer))
    console.set_cursor_pos(0x7FFF)  # = LV_TEXTAREA_CURSOR_LAST (scroll to end)


console_log("Display ready. Starting OBD-II...")

# --- 3. SETTINGS ---
# SN65HVD230 CAN transceiver on connector P4:
#   P4 IO17 -> transceiver CTX (TX)
#   P4 IO18 -> transceiver CRX (RX)
#   P4 3V3  -> transceiver 3V3
#   P4 GND  -> transceiver GND (+ OBD pin 5)
#   Transceiver CANH -> OBD pin 6, CANL -> OBD pin 14
# Do NOT use GPIO43/44: the ESP32 prints boot messages on GPIO43,
# which would be sent onto the car's CAN bus at every power-up.
CAN_TX = 17
CAN_RX = 18
CAN_BAUD = 500000          # most cars; try 250000 if no reply

BROADCAST_ID = 0x7DF       # standard OBD-II request ID
REPLY_FILTER = (0x7E8, 0x7F8)  # only accept ECU replies 0x7E8..0x7EF

# name: (PID, decode function, unit)
PIDS = {
    "RPM":     (0x0C, lambda d: ((d[3] << 8) | d[4]) // 4, "rpm"),
    "Speed":   (0x0D, lambda d: d[3], "km/h"),
    "Coolant": (0x05, lambda d: d[3] - 40, "C"),
    "Oil":     (0x5C, lambda d: d[3] - 40, "C"),  # not all cars support this
}


# --- 4. OBD-II PROGRAM (WRAPPED IN CRASH CATCHER) ---
def run_obd():
    from esp_can import CAN

    console_log("Initialising CAN (TX=%d, RX=%d, %d bps)..." % (CAN_TX, CAN_RX, CAN_BAUD))
    canBus = CAN(0, tx=CAN_TX, rx=CAN_RX, baudrate=CAN_BAUD,
                 mode=CAN.NORMAL, filter=REPLY_FILTER)

    def flush():
        # Throw away old messages so a late reply isn't mistaken for a new one
        while canBus.recv(0):
            pass

    def request_pid(pid, timeout_ms=200):
        if canBus.state() == CAN.BUS_OFF:
            canBus.restart()
        flush()
        payload = bytes([0x02, 0x01, pid, 0x55, 0x55, 0x55, 0x55, 0x55])
        try:
            canBus.send(BROADCAST_ID, payload)
        except OSError:
            return None

        start = time.ticks_ms()
        while time.ticks_diff(time.ticks_ms(), start) < timeout_ms:
            msg = canBus.recv(10)  # wait up to 10 ms per check
            if msg:
                canID, data, rtr, ext = msg
                if len(data) >= 4 and data[1] == 0x41 and data[2] == pid:
                    return data
        return None

    def heartbeat():
        if request_pid(0x00, 500):
            console_log("Heartbeat OK: ECU is awake.")
            return True
        if canBus.state() == CAN.BUS_OFF:
            console_log("CAN bus-off: check wiring / transceiver.")
        else:
            console_log("No response from ECU. Ignition on?")
        return False

    while not heartbeat():
        time.sleep(2)

    while True:
        for name, (pid, decode, unit) in PIDS.items():
            data = request_pid(pid)
            if data:
                console_log("%s: %s %s" % (name, decode(data), unit))
            else:
                console_log("%s: no reply" % name)
        time.sleep_ms(100)


try:
    run_obd()
except Exception as e:
    console.set_style_text_color(lv.color_hex(0xFF3333), 0)  # Red text on crash
    buf = io.StringIO()
    sys.print_exception(e, buf)
    console_log("CRASH DETECTED:")
    console_log(buf.getvalue())
