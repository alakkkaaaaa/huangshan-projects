"""Copy the built Hongqi app through the Solution console and verify on-device reads."""

import argparse
from base64 import b64encode
from binascii import crc_hqx
from datetime import datetime, timedelta, timezone
import json
from pathlib import Path
import re
import subprocess
import time

import serial

from package import crc32mpeg2


ROOT = Path(__file__).resolve().parent
INSTALLER = '/dynamic_app/qjs_app/JA_HQSetup'
DEST = '/dynamic_app/app/installer/'
PROMPT = re.compile(rb'msh [^>\r\n]*>')
FAULT = re.compile(rb'HardFault|hard fault on thread|stack overflow|Assertion failed', re.I)


def voice_probe(kind):
    header = bytes((kind, 0, 0))
    checksum = crc_hqx(header, 0xffff).to_bytes(2, 'little')
    return b'HQ!' + (header + checksum).hex().encode('ascii')


def encode_payload(data):
    """Pack repeated 16-bit pixels for large LVGL images."""
    if len(data) < 65536 or len(data) % 2:
        return data
    packed = bytearray()
    for offset in range(0, len(data), 2):
        low, high = data[offset:offset + 2]
        if packed and packed[-3] < 255 and packed[-2] == low and packed[-1] == high:
            packed[-3] += 1
        else:
            packed.extend((1, low, high))
    return bytes(packed) if len(packed) < len(data) else data


def script(files, payloads):
    # Commit the descriptor last so the loader only sees an app after all files verify.
    manifest = [[name, len(data), crc32mpeg2(data), len(payload)] for (name, data), payload in zip(files.items(), payloads)]
    literal = json.dumps(manifest, separators=(',', ':')).replace('"', "'")
    return """import * as os from 'os';import * as std from 'std';import {app} from 'lvapp';
const files=MANIFEST;
const base='/dynamic_app/qjs_app/JA_HQSetup/';
const dest='/dynamic_app/app/installer/';
const alphabet='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const table=new Uint32Array(256);for(let n=0;n<256;n++){let c=n<<24;for(let j=0;j<8;j++)c=c&0x80000000?(c<<1)^0x04c11db7:c<<1;table[n]=c;}
function crc(b){let c=0xffffffff;for(let j=0;j<b.length;j++)c=(c<<8)^table[(c>>>24)^b[j]];return c>>>0;}
function read64(s,n){let b=new Uint8Array(n),i=0,v=0,k=0;for(let j=0;j<s.length;j++){let c=s[j];if(c==='=')break;let p=alphabet.indexOf(c);if(p<0)continue;v=(v<<6)|p;k+=6;if(k>=8){k-=8;b[i++]=(v>>k)&255;}}if(i!==n)throw Error('size '+i+' expected '+n);return b;}
function unpack(b,n){if(b.length===n)return b;let out=new Uint8Array(n),p=0;for(let i=0;i<b.length;i+=3){for(let j=0;j<b[i];j++){out[p++]=b[i+1];out[p++]=b[i+2];}}if(p!==n)throw Error('bad image size');return out;}
function save(name,b){let path=dest+name;let fd=os.open(path,0x602,0);if(fd<0)throw Error('open '+name);try{if(os.write(fd,b.buffer,0,b.length)!==b.length)throw Error('write '+name);}finally{os.close(fd);}fd=os.open(path,0,0);if(fd<0)throw Error('read '+name);let r=new Uint8Array(b.length);try{if(os.read(fd,r.buffer,0,r.length)!==r.length)throw Error('short read');}finally{os.close(fd);}if(crc(r)!==crc(b))throw Error('verify '+name);}
class Setup extends app{start(){try{for(let i=0;i<files.length;i++){let f=files[i],s=std.loadFile(base+'p'+i);print('HQ_CHECK',f[0],s.length);let b=unpack(read64(s,f[3]),f[1]);if(crc(b)!==f[2])throw Error('payload '+f[0]);save(f[0],b);print('HQ_FILE',f[0],b.length);}print('HQ_INSTALL_OK');}catch(e){print('HQ_INSTALL_ERROR',String(e));}}}
globalThis.JA_HQSetup={root:Setup};""".replace('MANIFEST', literal).replace('\n', '')


class Console:
    def __init__(self, port, log):
        self.port = port
        self.log = log

    def read(self, seconds, until=None):
        result = bytearray()
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            chunk = self.port.read(self.port.in_waiting or 1)
            if not chunk:
                continue
            self.log.write(chunk)
            self.log.flush()
            result.extend(chunk)
            if FAULT.search(result):
                raise RuntimeError(f'Solution error: {bytes(result[-450:])!r}')
            if until and until.search(result):
                break
        return bytes(result)

    def send(self, value):
        raw = (value + '\r').encode('ascii')
        if len(raw) > 79:
            raise ValueError('Command exceeds Solution shell input size')
        for offset in range(0, len(raw), 8):
            self.port.write(raw[offset:offset + 8])
            time.sleep(.002)

    def command(self, value, seconds=3):
        self.send(value)
        result = self.read(seconds, PROMPT)
        if not PROMPT.search(result) or any(s in result for s in (b'command not found', b'Cannot', b'No such')):
            raise RuntimeError(f'Command failed: {value[:25]} {result[-300:]!r}')
        return result

    def wake(self):
        for _ in range(48):
            self.send('')
            if PROMPT.search(self.read(.5, PROMPT)):
                self.read(.25)
                self.command('pm_request 0')
                return
        raise RuntimeError('Solution console did not wake')

    def upload(self, filename, data):
        if '"' in data or '\\' in data:
            raise ValueError('Unsupported character in shell payload')
        width = 76 - len(f'echo "" {filename}')
        for offset in range(0, len(data), width):
            self.command(f'echo "{data[offset:offset + width]}" {filename}')
        listing = self.command('ls .')
        entry = re.search(rb'^' + re.escape(filename.encode('ascii')) + rb'\s+(\d+)\s*\r?$', listing, re.M)
        if not entry or int(entry.group(1)) != len(data):
            raise RuntimeError(f'Staged size differs for {filename}')
        print(f'Staged {filename}, {len(data)} bytes', flush=True)

    def stage(self, filename, data):
        for attempt in range(3):
            try:
                self.upload(filename, data)
                return
            except RuntimeError:
                if attempt == 2:
                    raise
                self.read(1)
                self.command(f'rm {filename}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--port', default='COM9')
    parser.add_argument('--boot-probe', required=True)
    parser.add_argument('--files', default=ROOT / 'build/install', type=Path)
    parser.add_argument('--app', choices=('hongqi', 'focus'), default='hongqi')
    parser.add_argument('--log', default=ROOT / 'install-uart.log', type=Path)
    parser.add_argument('--pause-touch', action='store_true', help='Power down touch during serial staging')
    parser.add_argument('--resume', action='store_true', help='Use the payload files already staged on the watch')
    parser.add_argument('--update-module', action='store_true', help='Replace only the installed Hongqi code module')
    parser.add_argument('--only', nargs='+', help='Update selected files from an existing installation')
    parser.add_argument('--check-voice', action='store_true', help='Verify the voice link immediately after startup')
    parser.add_argument('--sync-clock', action='store_true', help='Set the watch to Hong Kong time after reboot')
    args = parser.parse_args()
    files = {path.name: path.read_bytes() for path in sorted(args.files.iterdir()) if path.is_file()}
    if args.only:
        files = {name: files[name] for name in args.only}
    elif args.update_module:
        files = {'hongqi.so': files['hongqi.so']}
    else:
        descriptor = f'{args.app}.dsc'
        files[descriptor] = files.pop(descriptor)
    payloads = [encode_payload(data) for data in files.values()]
    subprocess.run([args.boot_probe, '-c', 'SF32LB52', '-p', args.port, '-b', '460800',
                    '--connect-attempts', '2', '--after', 'soft_reset', 'read_flash',
                    f'{ROOT / "probe.bin"}@0x12000000:0x1000'], check=True)
    port = serial.Serial(port=None, baudrate=1000000, timeout=.02, write_timeout=2)
    port.port = args.port
    port.dtr = port.rts = False
    with port, args.log.open('wb') as log:
        console = Console(port, log)
        console.wake()
        if args.pause_touch:
            console.command('tp_ctrl off')
            console.command('ulog_lvl 3')
            console.read(5)
        if args.update_module:
            console.command('cd /dynamic_app/app/installer')
            listing = console.command('ls .', 8)
            if b'hongqi.so' not in listing:
                raise RuntimeError('No installed Hongqi module to update')
            if b'hongqi.prev' not in listing:
                console.command('cp hongqi.so hongqi.prev')
        console.command(f'mkdir {INSTALLER}')
        console.command(f'cd {INSTALLER}')
        payload_names = [f'p{i}' for i in range(len(files))]
        for name in ['JA_HQSetup_main.js', *([] if args.resume else payload_names)]:
            listing = console.command('ls .')
            if re.search(rb'\r?\n' + name.encode() + rb'\s', listing):
                console.command(f'rm {name}')
        example = '/dynamic_app/qjs_app/JA_app1/JA_app1'
        console.command(f'cp {example}_language.js JA_HQSetup_language.js')
        console.command(f'cp {example}_thumb.bin JA_HQSetup_thumb.bin')
        console.stage('JA_HQSetup_main.js', script(files, payloads))
        if not args.resume:
            for index, data in enumerate(payloads):
                console.stage(f'p{index}', b64encode(data).decode('ascii'))
        console.send('reboot')
        time.sleep(.4)
        console.wake()
        console.send('app_run JA_HQSetup')
        result = console.read(40, re.compile(rb'HQ_INSTALL_(?:OK|ERROR)'))
        if b'HQ_INSTALL_OK' not in result or result.count(b'HQ_FILE') != len(files):
            raise RuntimeError(f'App installation did not verify: {result[-600:]!r}')
        print(f'All {args.app} app files passed on-device CRC verification.', flush=True)
        console.send('app_goback')
        console.read(1)
        console.command(f'cd {INSTALLER}')
        for name in ['JA_HQSetup_main.js', 'JA_HQSetup_language.js', 'JA_HQSetup_thumb.bin',
                     *(f'p{i}' for i in range(len(files)))]:
            console.command(f'rm {name}')
        console.command('cd /')
        console.command(f'rm {INSTALLER}')
        console.send('reboot')
        time.sleep(.4)
        console.wake()
        if args.sync_clock:
            clock = datetime.now(timezone(timedelta(hours=8)))
            console.command(f'show_date {clock.year} {clock.month} {clock.day} {clock.hour} {clock.minute} {clock.second}')
        console.command('pm_release 0')
        console.send(f'app_run {args.app}')
        prefix = b'HQ:' if args.app == 'hongqi' else b'Focus:'
        result = console.read(20, re.compile(prefix + rb' resumed'))
        if prefix + b' page ready' not in result or prefix + b' resumed' not in result:
            raise RuntimeError(f'{args.app} startup did not verify: {result[-1200:]!r}')
        print(f'{args.app} opened and resumed inside Solution.', flush=True)
        if args.check_voice:
            pong = re.compile(rb'(?:^|[\r\n])' + voice_probe(2) + rb'\r*\n')
            for _ in range(8):
                port.write(voice_probe(1) + b'\n')
                if pong.search(console.read(.5, pong)):
                    print('Hongqi answered the voice bridge ping.', flush=True)
                    break
            else:
                raise RuntimeError('Hongqi started, but the voice link did not answer')


if __name__ == '__main__':
    main()
