from datetime import datetime, timedelta, timezone
from pathlib import Path
import re
import subprocess
import sys
import serial
from agent_bridge import ConsoleLink, TEST_INPUT, respond
from install import Console
from bridge import PING, PONG

root = Path(__file__).resolve().parent
if len(sys.argv) > 1:
    subprocess.run([sys.argv[1], '-c', 'SF32LB52', '-p', 'COM9', '-b', '460800',
                    '--connect-attempts', '2', '--after', 'soft_reset', 'read_flash',
                    f'{root / "voice-probe.bin"}@0x12000000:0x1000'], check=True)
port = serial.Serial(port=None, baudrate=1000000, timeout=.035, write_timeout=2)
port.port = 'COM9'
port.dtr = port.rts = False
with port, (root / 'animation-smoke.log').open('wb', buffering=0) as log:
    link, console = ConsoleLink(port, log), Console(port, log)
    for _ in range(8):
        link.send(PING)
        if link.receive(.5) == (PONG, b''):
            break
    else:
        console.wake()
        clock = datetime.now(timezone(timedelta(hours=8)))
        console.command(f'show_date {clock.year} {clock.month} {clock.day} {clock.hour} {clock.minute} {clock.second}')
        console.command('pm_release 0')
        console.send('app_run hongqi')
        assert b'HQ: resumed' in console.read(12, re.compile(rb'HQ: resumed'))
        for _ in range(10):
            link.send(PING)
            if link.receive(.5) == (PONG, b''):
                break
        else:
            raise RuntimeError('Voice handshake failed')
    link.send_wait(TEST_INPUT)
    respond(link, '你叫什么名字？', 'deepseek-flash')
    assert b'HQ: playback finished' in console.read(10, re.compile(rb'HQ: playback finished'))
    print('Updated voice playback finished on the watch.', flush=True)
