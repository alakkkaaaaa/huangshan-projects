"""Prepare the lock and AI key shortcuts for the verified Solution image."""

import argparse
import hashlib
from pathlib import Path
import struct
import subprocess
from zipfile import ZipFile


FLASH_BASE = 0x12000000
CODE_BASE = 0x120E8000
HOOK_SECTOR = 0x12220000
HOOK = 0x12220920
SHORTCUT_SECTOR = 0x12438000
PANEL_SECTOR = 0x121EE000
PANEL_HOOKS = {0x121EE6E2: bytes.fromhex("44f143f8"), 0x121EE73C: bytes.fromhex("44f116f8")}
PANEL_HELPER = SHORTCUT_SECTOR + 0x10
RTC_SECTOR = 0x12219000
RTC_HOOK = 0x12219DE0
RTC_HELPER = SHORTCUT_SECTOR + 0x40
SECTOR = 4096
ORIGINAL = bytes.fromhex("204616f02ffc")


def thumb_bl(address, destination):
    displacement = destination - (address + 4)
    if displacement & 1 or not -(1 << 24) <= displacement < (1 << 24):
        raise ValueError("Destination is outside range of Thumb BL")
    high = (displacement >> 24) & 1
    j1 = ((displacement >> 23) & 1) ^ high ^ 1
    j2 = ((displacement >> 22) & 1) ^ high ^ 1
    return struct.pack("<HH", 0xF000 | (high << 10) | ((displacement >> 12) & 0x3FF),
                       0xD000 | (j1 << 13) | (j2 << 11) | ((displacement >> 1) & 0x7FF))


def flash_tool(tool, port, *arguments):
    subprocess.run([tool, "-c", "SF32LB52", "-p", port, "-b", "460800",
                    "--connect-attempts", "2", "--after", "soft_reset", *arguments], check=True)


def probe(tool, port, output):
    flash_tool(tool, port, "read_flash", f"{output / 'button-live.bin'}@{HOOK_SECTOR:#x}:{SECTOR:#x}",
               f"{output / 'shortcut-live.bin'}@{SHORTCUT_SECTOR:#x}:{SECTOR:#x}",
               f"{output / 'panel-live.bin'}@{PANEL_SECTOR:#x}:{SECTOR:#x}",
               f"{output / 'rtc-live.bin'}@{RTC_SECTOR:#x}:{SECTOR:#x}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--backup", type=Path, required=True)
    parser.add_argument("--blob", type=Path, required=True)
    parser.add_argument("--previous-body", type=Path, help="Verified older shortcut sector allowed for an update")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--boot-probe")
    parser.add_argument("--port", default="COM9")
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    with ZipFile(args.source) as archive:
        code = archive.read("watch_sf32lb52-ulp_GCC/ER_IROM1.bin")
    backup = args.backup.read_bytes()
    code_offset = CODE_BASE - FLASH_BASE
    if backup[code_offset:code_offset + len(code)] != code or CODE_BASE + len(code) > SHORTCUT_SECTOR:
        raise SystemExit("Original HCPU code does not match the official firmware image.")

    hook_offset = HOOK_SECTOR - FLASH_BASE
    shortcut_offset = SHORTCUT_SECTOR - FLASH_BASE
    official = backup[hook_offset:hook_offset + SECTOR]
    blank = b"\xff" * SECTOR
    blob = args.blob.read_bytes()
    original_call = HOOK - HOOK_SECTOR
    if len(official) != SECTOR or official[original_call:original_call + 6] != ORIGINAL:
        raise SystemExit("Unexpected original PA43 call site.")
    if backup[shortcut_offset:shortcut_offset + SECTOR] != blank or not 0 < len(blob) <= SECTOR:
        raise SystemExit("Reserved sector is unavailable for the shortcut.")
    # r4 is the action and r6 is the source GPIO at this call site.
    call = thumb_bl(HOOK, SHORTCUT_SECTOR) + bytes.fromhex("00bf")
    hook = official[:original_call] + call + official[original_call + len(call):]
    panel_offset = PANEL_SECTOR - FLASH_BASE
    panel_original = backup[panel_offset:panel_offset + SECTOR]
    panel = bytearray(panel_original)
    for address, expected in PANEL_HOOKS.items():
        offset = address - PANEL_SECTOR
        if panel[offset:offset + 4] != expected:
            raise SystemExit("Unexpected original display power call site.")
        panel[offset:offset + 4] = thumb_bl(address, PANEL_HELPER)
    panel = bytes(panel)
    rtc_offset = RTC_SECTOR - FLASH_BASE
    rtc_original = backup[rtc_offset:rtc_offset + SECTOR]
    rtc_hook = RTC_HOOK - RTC_SECTOR
    if rtc_original[rtc_hook:rtc_hook + 4] != bytes.fromhex("7bf7fcfb"):
        raise SystemExit("Unexpected original RTC initialization call site.")
    rtc = rtc_original[:rtc_hook] + thumb_bl(RTC_HOOK, RTC_HELPER) + rtc_original[rtc_hook + 4:]
    body = blob.ljust(SECTOR, b"\xff")
    previous = args.previous_body.read_bytes() if args.previous_body else None
    if previous is not None and len(previous) != SECTOR:
        raise SystemExit("Previous shortcut must be one complete flash sector.")
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "button-original.bin").write_bytes(official)
    (args.output / "shortcut-original.bin").write_bytes(blank)
    (args.output / "button-patched.bin").write_bytes(hook)
    (args.output / "shortcut-patched.bin").write_bytes(body)
    (args.output / "panel-original.bin").write_bytes(panel_original)
    (args.output / "panel-patched.bin").write_bytes(panel)
    (args.output / "rtc-original.bin").write_bytes(rtc_original)
    (args.output / "rtc-patched.bin").write_bytes(rtc)
    print(f"Verified official HCPU SHA256 {hashlib.sha256(code).hexdigest()}", flush=True)
    if not args.apply:
        return
    if not args.boot_probe:
        parser.error("--apply requires --boot-probe")
    probe(args.boot_probe, args.port, args.output)
    live_hook = (args.output / "button-live.bin").read_bytes()
    live_body = (args.output / "shortcut-live.bin").read_bytes()
    live_panel = (args.output / "panel-live.bin").read_bytes()
    live_rtc = (args.output / "rtc-live.bin").read_bytes()
    if live_rtc not in (rtc_original, rtc):
        raise SystemExit("The board RTC sector differs from the verified image.")
    if live_panel not in (panel_original, panel):
        raise SystemExit("The board display sector differs from the verified image.")
    if live_hook == hook and live_body == body and live_panel == panel and live_rtc == rtc:
        print("Button shortcuts already installed and verified.", flush=True)
        return
    fresh = live_hook == official and live_body in (blank, body)
    update = live_hook == hook and (live_body == body or (previous is not None and live_body == previous))
    if not (fresh or update):
        raise SystemExit("The board sectors differ from the verified source image.")
    changes = []
    if live_body != body:
        changes.append(f"{args.output / 'shortcut-patched.bin'}@{SHORTCUT_SECTOR:#x}")
    if live_panel != panel:
        changes.append(f"{args.output / 'panel-patched.bin'}@{PANEL_SECTOR:#x}")
    if live_rtc != rtc:
        changes.append(f"{args.output / 'rtc-patched.bin'}@{RTC_SECTOR:#x}")
    if fresh:
        changes.append(f"{args.output / 'button-patched.bin'}@{HOOK_SECTOR:#x}")
    flash_tool(args.boot_probe, args.port, "write_flash", "--verify", *changes)
    probe(args.boot_probe, args.port, args.output)
    if ((args.output / "button-live.bin").read_bytes() != hook
            or (args.output / "shortcut-live.bin").read_bytes() != body
            or (args.output / "panel-live.bin").read_bytes() != panel
            or (args.output / "rtc-live.bin").read_bytes() != rtc):
        raise SystemExit("Button shortcuts did not verify on read-back.")
    print("Button, display and RTC sectors verified byte for byte.", flush=True)


if __name__ == "__main__":
    main()
