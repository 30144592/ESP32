# CAN self-test - no transceiver and no car needed.
#
# Wiring for this test only:
#   Connect a jumper wire between P4 IO17 and P4 IO18.
#   (TX is looped straight back into RX.)
#
# Run with MicroPico: open this file -> Ctrl+Shift+P -> "MicroPico: Run file"
# Remove the jumper wire afterwards.

import time
from esp_can import CAN

can = CAN(0, tx=17, rx=18, baudrate=500000, mode=CAN.NO_ACK)
print("Started:", can)

ok = 0
for i in range(5):
    payload = bytes([0x02, 0x01, 0x0C, i, 0x55, 0x55, 0x55, 0x55])
    can.send(0x7DF, payload)
    msg = can.recv(200)
    if msg:
        can_id, data, rtr, ext = msg
        print("Sent and received ID 0x%X data %s" % (can_id, data.hex()))
        if can_id == 0x7DF and data == payload:
            ok += 1
    else:
        print("Nothing received - is the IO17-IO18 jumper in place?")
    time.sleep_ms(200)

print("Status:", can.info())
can.deinit()

if ok == 5:
    print("PASS: CAN controller works (5/5)")
else:
    print("FAIL: only %d/5 messages came back" % ok)
