# Copyright 2026 Kyosuke Inoue
# SPDX-License-Identifier: Apache-2.0
"""Reset the board and log its serial output until DONE. Usage: monitor.py PORT LOG [TIMEOUT_S]"""
import sys
import time

import serial

port, log, limit = sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 90
s = serial.Serial(port, 115200, timeout=0.5)
s.dtr = False
s.rts = True
time.sleep(0.1)
s.rts = False
end, buf = time.time() + limit, b""
while time.time() < end and b"\nDONE" not in buf and b"Guru Meditation" not in buf:
    buf += s.read(4096)
open(log, "wb").write(buf)
print("finished" if b"\nDONE" in buf else "CRASH" if b"Guru" in buf else "TIMEOUT")
