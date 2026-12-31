"""Build small LVGL overlays from the original desk pet animation."""

from pathlib import Path
import sys

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'hongqi-board'))
from make_girl_assets import blink, emit, speaking  # noqa: E402


def main():
    with Image.open(sys.argv[1]) as source:
        original = source.convert('RGB')
    sprite = original.resize((119, 119), Image.Resampling.NEAREST)
    base = sprite.resize((230, 230), Image.Resampling.NEAREST)
    parts = ['#include "lvgl.h"\n']
    for name, pose in (
        ('half', blink(sprite, half=True)),
        ('closed', blink(sprite, half=False)),
        ('small', speaking(sprite, wide=False)),
        ('open', speaking(sprite, wide=True)),
    ):
        parts.append(emit(f'hq_{name}', pose.resize((230, 230), Image.Resampling.NEAREST), base))
    Path(sys.argv[2]).write_text('\n'.join(parts), encoding='ascii')


if __name__ == '__main__':
    main()
