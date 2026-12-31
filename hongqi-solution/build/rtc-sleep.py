from datetime import datetime, timedelta, timezone
from pathlib import Path
import re
import subprocess
import sys
import time

from install import Console
from agent_bridge import make_port

root = Path(__file__).resolve().parent
subprocess.run([sys.argv[1], '-c', 'SF32LB52', '-p', 'COM9', '-b', '460800',
                '--connect-attempts', '2', '--after', 'soft_reset', 'read_flash',
                f'{root / "rtc-sleep-probe.bin"}@0x12000000:0x1000'], check=True)
date = re.compile(rb'\w{3} \w{3}\s+\d+ \d\d:\d\d:\d\d \d{4}')

def stamp(console):
    raw = console.command('show_date')
    value = date.search(raw)
    assert value, raw[-350:]
    return datetime.strptime(value.group().decode('ascii'), '%a %b %d %H:%M:%S %Y')

with make_port('COM9') as port, (root / 'rtc-sleep.log').open('wb', buffering=0) as log:
    console = Console(port, log)
    console.wake()
    clock = datetime.now(timezone(timedelta(hours=8)))
    console.command(f'show_date {clock.year} {clock.month} {clock.day} {clock.hour} {clock.minute} {clock.second}')
    console.send('app_run Tileview')
    console.read(2)
    before = stamp(console)
    started = time.monotonic()
    result = console.read(30)
    slept = b'drv.lcd: display off' in result
    after = stamp(console)
    elapsed = time.monotonic() - started
    console.command('pm_release 0')
    seconds = (after - before).total_seconds()
    print(f'Board clock {seconds:.0f}s, PC {elapsed:.1f}s, GUI suspended: {slept}')
    assert abs(seconds - elapsed) < 1.5
