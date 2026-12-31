import argparse
import os
import time

from serial import Serial
from bridge import packet, PING, PONG

parser = argparse.ArgumentParser()
parser.add_argument('--seconds', type=float, default=35)
args = parser.parse_args()
port = Serial(baudrate=460800, timeout=.05, write_timeout=1)
port.dtr = port.rts = False
port.port = 'COM9'
with port, open(os.path.join(os.path.dirname(__file__), 'boot-uart.bin'), 'wb') as output:
    started = time.monotonic()
    next_ping = started + 1
    received = bytearray()
    print('Listening to COM9 at 460800.', flush=True)

    while time.monotonic() - started < args.seconds:
        data = port.read(port.in_waiting or 1)
        if data:
            output.write(data)
            output.flush()
            received.extend(data)
            for line in data.decode('ascii', errors='replace').splitlines():
                if any(c.isalnum() for c in line):
                    print(f'{time.monotonic()-started:.2f}s {line}', flush=True)
        if time.monotonic() >= next_ping:
            port.write(packet(PING))
            next_ping = time.monotonic() + 1.5
        if packet(PONG) in received:
            print('PONG received.', flush=True)
            break
    print(f'Received {len(received)} bytes.', flush=True)