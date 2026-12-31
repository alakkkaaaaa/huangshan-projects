"""Build a Solution v2.4 dynamic app ZIP and verify all imports and CRCs."""

import re
import struct
import sys
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED


ROOT = Path(__file__).resolve().parent
APP = 'hongqi'
FIRMWARE_MAP = Path('D:/Edge_download/2026-10-10/y/work/game2048/reference/hcpu.map')
PORTRAIT = ROOT.parent / 'hongqi-board/portrait/pixel-girl.png'
ALLOWED_RELOCATIONS = {2, 21, 22, 23}  # ABS32, GLOB_DAT, JUMP_SLOT, RELATIVE


def crc32mpeg2(data):
    crc = 0xffffffff
    for value in data:
        crc ^= value << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return crc


def pack(data):
    padded = data + b'\0' * (-len(data) % 4)
    return padded + struct.pack('<I', crc32mpeg2(padded))


def verify_module(data, exports, entrypoint):
    assert data[:7] == b'\x7fELF\x01\x01\x01'
    assert struct.unpack_from('<HH', data, 16) == (3, 40)
    table = struct.unpack_from('<I', data, 32)[0]
    size, count = struct.unpack_from('<HH', data, 46)
    sections = [struct.unpack_from('<10I', data, table + i * size) for i in range(count)]
    dynsym = next(section for section in sections if section[1] == 11)
    strings = sections[dynsym[6]]
    symbols = data[strings[4]:strings[4] + strings[5]]
    found, missing = set(), set()
    for offset in range(dynsym[4], dynsym[4] + dynsym[5], dynsym[9]):
        name, _, _, _, _, section = struct.unpack_from('<IIIBBH', data, offset)
        if name:
            name = symbols[name:symbols.index(0, name)].decode('ascii')
            if section:
                found.add(name)
            elif name not in exports:
                missing.add(name)
    assert entrypoint in found, entrypoint
    assert not missing, f'Missing firmware exports: {sorted(missing)}'
    for section in sections:
        if section[1] == 9:
            for offset in range(section[4], section[4] + section[5], section[9]):
                _, info = struct.unpack_from('<II', data, offset)
                assert info & 255 in ALLOWED_RELOCATIONS, info & 255


def image_bin(image, size):
    from PIL import Image

    image = image.resize((size, size), Image.Resampling.NEAREST)
    header = struct.pack('<I', 4 | (size << 10) | (size << 21))
    pixels = bytearray()
    for r, g, b in image.getdata():
        rgb565 = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        pixels.extend(rgb565.to_bytes(2, 'little'))
    return header + pixels


def descriptor(app=APP):
    values = {6: app, 10: app, 8: f'{app}.so', 9: f'{app}_tn.bin', 7: f'{app}_res.so'}
    fields = bytearray()
    for kind, value in values.items():
        data = value.encode('ascii') + b'\0'
        fields.extend(bytes((kind, len(data))) + data)
    return fields


def firmware_exports():
    exports = set(re.findall(r'^\s+0x[0-9a-f]+\s+__rtmsym_(\w+)\s*$',
                             FIRMWARE_MAP.read_text(encoding='utf-8', errors='replace'), re.M))
    return {name for name in exports if not name.endswith('_name')}


def app_files(build, app, modules):
    exports = firmware_exports()
    files = {f'{app}.dsc': descriptor(app)}
    for name, entrypoint in modules:
        filename = f'{name}.so'
        binary = (build / filename).read_bytes()
        verify_module(binary, exports, entrypoint)
        files[filename] = binary
    return files


def write_package(build, app, files):
    prefix = 'dynamic_app/app/installer/'
    install = build / 'install'
    install.mkdir(exist_ok=True)
    path = build / f'{app}.zip'
    with ZipFile(path, 'w', ZIP_DEFLATED) as package:
        for name, data in files.items():
            (install / name).write_bytes(data)
            package.writestr(prefix + name, pack(data))
    with ZipFile(path) as package:
        assert package.testzip() is None
        for name in files:
            data = package.read(prefix + name)
            assert int.from_bytes(data[-4:], 'little') == crc32mpeg2(data[:-4])
    print(f'{path}: module imports and package CRCs verified')


def main():
    from PIL import Image

    build = Path(sys.argv[1]).resolve()
    files = app_files(build, APP, [(APP, 'module_init'), (f'{APP}_res', 'lv_i18n_lang_pack')])
    with Image.open(PORTRAIT) as source:
        portrait = source.convert('RGB')
    files[f'{APP}_tn.bin'] = image_bin(portrait, 90)
    # Use the same pixel grid as the animated eye and mouth overlays.
    files[f'{APP}_portrait.bin'] = image_bin(portrait.resize((119, 119), Image.Resampling.NEAREST), 230)
    write_package(build, APP, files)


if __name__ == '__main__':
    main()
