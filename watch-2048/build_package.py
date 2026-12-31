"""Build a Solution QuickJS package. Source .js files remain plain UTF-8.

The device package uses 4-byte alignment (spaces) followed by CRC32/MPEG-2
in little endian. This format was checked against all five shipped JA apps.
"""
from pathlib import Path
import struct, zipfile, json, hashlib

ROOT = Path(__file__).resolve().parent
def crc32mpeg2(data):
    crc = 0xffffffff
    for value in data:
        crc ^= value << 24
        for _ in range(8):
            crc = ((crc << 1) ^ (0x04c11db7 if crc & 0x80000000 else 0)) & 0xffffffff
    return crc

def pack(data):
    return data + struct.pack('<I', crc32mpeg2(data))

def icon():
    from PIL import Image, ImageDraw, ImageFont
    im = Image.new('RGB', (360, 360), '#000000')
    draw = ImageDraw.Draw(im)
    draw.ellipse((4,4,355,355), fill='#edc22e')
    font = ImageFont.truetype('C:/Windows/Fonts/arialbd.ttf', 104)
    draw.text((180,180), '2048', font=font, fill='#483d24', anchor='mm')
    im = im.resize((90,90), Image.Resampling.LANCZOS)
    im.save(ROOT/'icon.png')
    # LVGL v8 TRUE_COLOR (RGB565), 11-bit width and height fields.
    header = struct.pack('<I', 4 | (90 << 10) | (90 << 21))
    pixels = b''.join(struct.pack('<H', ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
                      for r,g,b in im.get_flattened_data())
    return pack(header + pixels)

def main():
    package = ROOT/'JA_2048.zip'
    prefix = 'dynamic_app/qjs_app/JA_2048/'
    files = {}
    for p in sorted((ROOT/'src').glob('*.js')):
        data = p.read_bytes()
        data += b' ' * (-len(data) % 4)
        files[p.name] = pack(data)
    files['JA_2048_thumb.bin'] = icon()
    (ROOT/'JA_2048_thumb.bin').write_bytes(files['JA_2048_thumb.bin'][:-4])
    with zipfile.ZipFile(package, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items(): z.writestr(prefix+name, data)
    # Verify every member including thumbnail and source checksum round-trip.
    with zipfile.ZipFile(package) as z:
        assert z.testzip() is None
        for name in z.namelist():
            data = z.read(name)
            assert len(data) % 4 == 0
            assert struct.unpack('<I',data[-4:])[0] == crc32mpeg2(data[:-4])
    result = {'target':'Solution v2.4.0.34 / SF32LB525 / 390x450',
              'package':package.name, 'bytes':package.stat().st_size,
              'sha256':hashlib.sha256(package.read_bytes()).hexdigest(),
              'files':{n:len(d) for n,d in files.items()},
              'verification':'ZIP and CRC passed; see hardware-install-status.json for device validation'}
    (ROOT/'package-manifest.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps(result,ensure_ascii=False,indent=2))
if __name__ == '__main__': main()
