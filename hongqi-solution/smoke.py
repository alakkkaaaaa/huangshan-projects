"""Exercise the installed app via the Solution console after a soft reboot."""

import argparse
from pathlib import Path
import re
import subprocess

import serial

from agent_bridge import ConsoleLink, TEST_INPUT, answer
from bridge import INPUT_FINAL, PING, PONG, REPLY_CAPTION, reply, synthesize
from install import Console


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--boot-probe', required=True)
    parser.add_argument('--port', default='COM9')
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    model = 'deepseek-flash'
    prompt = '请用一句短话介绍自己'
    deepseek = reply(prompt, model)
    print(f'DeepSeek：{deepseek}', flush=True)
    pcm = synthesize(deepseek)
    print(f'GPT-SoVITS：{len(pcm)} 字节 PCM', flush=True)
    subprocess.run([args.boot_probe, '-c', 'SF32LB52', '-p', args.port, '-b', '460800',
                    '--connect-attempts', '2', '--after', 'soft_reset', 'read_flash',
                    f'{root / "probe.bin"}@0x12000000:0x1000'], check=True)
    port = serial.Serial(port=None, baudrate=1000000, timeout=.025, write_timeout=2)
    port.port = args.port
    port.dtr = port.rts = False
    with port, (root / 'smoke-uart.log').open('wb') as log:
        console = Console(port, log)
        link = ConsoleLink(port)
        console.wake()
        console.command('pm_release 0')
        console.send('app_run hongqi')
        if b'HQ: resumed' not in console.read(20, re.compile(rb'HQ: resumed')):
            raise RuntimeError('Hongqi did not start')
        for _ in range(8):
            link.send(PING)
            if link.receive(.4) == (PONG, b''):
                break
        else:
            raise RuntimeError('Voice handshake failed')
        link.send_wait(TEST_INPUT)
        link.caption(INPUT_FINAL, prompt)
        link.caption(REPLY_CAPTION, deepseek)
        link.play(pcm)
        result = console.read(18, re.compile(rb'HQ: playback finished'))
        if b'HQ: playback finished' not in result:
            raise RuntimeError(f'Board did not report finishing playback: {result[-500:]!r}')
        print('手表已完成播放。', flush=True)
        link.send(PING)
        link.send_wait(TEST_INPUT)
        link.caption(INPUT_FINAL, '计时二十秒')
        result = answer(link, '计时二十秒', model)
        link.caption(REPLY_CAPTION, result)
        if result != '已开始 20 秒计时。':
            raise RuntimeError(f'Unexpected timer result: {result}')
        print(f'手表：{result}', flush=True)


if __name__ == '__main__':
    main()
