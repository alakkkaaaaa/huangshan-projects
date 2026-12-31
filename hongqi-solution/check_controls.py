"""Verify the installed voice actions against the stock watch services."""

import argparse
from datetime import datetime, timedelta, timezone
from pathlib import Path
import re

import serial

from agent_bridge import ConsoleLink, TEST_INPUT, TEXT_DONE, answer, respond
from bridge import INPUT_FINAL, PING, PONG, REPLY_CAPTION
from install import Console
from prepare_shortcut import flash_tool


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--boot-probe", required=True)
    parser.add_argument("--port", default="COM9")
    parser.add_argument("--wait-alarm", action="store_true")
    parser.add_argument("--sync-clock", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    flash_tool(args.boot_probe, args.port, "read_flash", f"{root / 'probe.bin'}@0x12000000:0x1000")
    port = serial.Serial(port=None, baudrate=1000000, timeout=.025, write_timeout=2)
    port.port = args.port
    port.dtr = port.rts = False
    with port, (root / "controls-uart.log").open("wb") as log:
        console = Console(port, log)
        link = ConsoleLink(port, log)
        console.wake()
        if args.sync_clock:
            now = datetime.now(timezone(timedelta(hours=8)))
            console.command(f"show_date {now.year} {now.month} {now.day} {now.hour} {now.minute} {now.second}")
        board_time = None
        for command in ("show_date", "alarm dump", "music_cmd local", "music_cmd play", "music_cmd pause"):
            console.send(command)
            result = console.read(.6)
            lines = result.decode(errors="replace").splitlines()
            for line in lines:
                if re.search(r'mp3ctrl_(?:open|pause|resume)|local_music_play|alarm |\d{1,2}:\d{2}:\d{2}', line):
                    print(line.strip(), flush=True)
                if command == "show_date" and re.search(r'\b\d{1,2}:\d{2}:\d{2}\b', line):
                    board_time = re.search(r'\b\d{1,2}:\d{2}:\d{2}\b', line).group()
        console.command("pm_release 0")
        console.send("app_run hongqi")
        if b"HQ: resumed" not in console.read(20, re.compile(rb"HQ: resumed")):
            raise RuntimeError("Hongqi did not start after the system patch")
        for _ in range(8):
            link.send(PING)
            if link.receive(.4) == (PONG, b""):
                break
        else:
            raise RuntimeError("Voice handshake failed")
        for phrase in ("继续播放音乐", "设置二十五点闹钟"):
            link.send_wait(TEST_INPUT)
            respond(link, phrase, "deepseek-flash", quiet=True)
        if args.wait_alarm:
            if not board_time:
                raise RuntimeError("Could not read board time from show_date")
            test_at = datetime.strptime(board_time, "%H:%M:%S") + timedelta(minutes=2)
            phrase = f"设置{test_at:%H:%M}的闹钟"
            link.send_wait(TEST_INPUT)
            link.caption(INPUT_FINAL, phrase)
            result = answer(link, phrase, "deepseek-flash")
            if not result.startswith("已设置"):
                raise RuntimeError(result)
            print(f"洪起：{result}", flush=True)
            link.caption(REPLY_CAPTION, result)
            link.send_wait(TEXT_DONE)
            fired = re.compile(rb'popup_run[^\r\n]*alarm|alarm_process_in_gui_thread_cb|alarm_hw_callback', re.I)
            for _ in range(4):
                if fired.search(console.read(35, fired)):
                    print("RTC test alarm fired.", flush=True)
                    break
            else:
                raise RuntimeError("No RTC trigger in the test window")


if __name__ == "__main__":
    main()
