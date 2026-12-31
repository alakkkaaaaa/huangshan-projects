"""Package the standalone Solution app and its on-watch service."""

import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'hongqi-solution'))
from package import app_files, image_bin, write_package  # noqa: E402


def icon():
    image = Image.new('RGB', (64, 64), '#15212b')
    draw = ImageDraw.Draw(image)
    draw.ellipse((10, 16, 54, 58), fill='#eb7b71')
    draw.ellipse((23, 12, 41, 55), fill='#eb7b71')
    draw.polygon([(31, 21), (20, 12), (28, 12), (32, 7), (36, 12),
                  (44, 12), (35, 21)], fill='#92e4b7')
    draw.line([(25, 37), (30, 42), (40, 31)], fill='#fff5e9', width=4, joint='curve')
    return image_bin(image, 64)


def main():
    build = Path(sys.argv[1]).resolve()
    files = app_files(build, 'focus', [('focus', 'module_init'), ('focus_core', 'focus_service_v1'),
                                       ('focus_res', 'lv_i18n_lang_pack')])
    files['focus_tn.bin'] = icon()
    write_package(build, 'focus', files)


if __name__ == '__main__':
    main()
