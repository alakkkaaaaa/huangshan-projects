from pathlib import Path
from math import cos, sin, radians
from PIL import Image

root = Path(__file__).resolve().parent
source = root.parent / 'preview/assets/pixel-person'
width, height = 238, 246
eyes = [(365,461,112,86,-15), (563,417,121,96,-18)]
mouth = [(522,676,128,84,-17)]

def coverage(x, y, ellipses):
    ox, oy = (x+.5)*1086/width, (y+.5)*1448/height
    value = 0
    for cx,cy,rx,ry,degrees in ellipses:
        a = radians(degrees)
        dx,dy = ox-cx,oy-cy
        u,v = dx*cos(a)+dy*sin(a), -dx*sin(a)+dy*cos(a)
        t = (u*u/(rx*rx)+v*v/(ry*ry)) ** .5
        value = max(value, min(1, max(0, (1.10-t)/.20)))
    return value

def emit(name, file, mask=None):
    im = Image.open(source / (file + '.png')).convert('RGBA').resize(
        (width,height), Image.Resampling.LANCZOS)
    x0 = y0 = 0
    if mask:
        alpha = Image.new('L', im.size)
        alpha.putdata([round(im.getpixel((x,y))[3]*coverage(x,y,mask))
                       for y in range(height) for x in range(width)])
        im.putalpha(alpha)
        x0,y0,x1,y1 = alpha.getbbox()
        im = im.crop((x0,y0,x1,y1))
    else:
        im = Image.alpha_composite(Image.new('RGBA', im.size, '#171e2b'), im)
    data = bytearray()
    for r,g,b,a in im.getdata():
        rgb = ((r>>3)<<11) | ((g>>2)<<5) | (b>>3)
        data.extend((rgb&255,rgb>>8))
        if mask:
            data.append(a)
    cf = 'LV_IMG_CF_TRUE_COLOR_ALPHA' if mask else 'LV_IMG_CF_TRUE_COLOR'
    w,h = im.size
    rows = '\n'.join('    '+','.join(map(str,data[i:i+24]))+',' for i in range(0,len(data),24))
    return (f'static const LV_ATTRIBUTE_MEM_ALIGN uint8_t {name}_data[] = {{\n{rows}\n}};\n'
            f'const lv_img_dsc_t {name} = {{ .header = {{ .cf = {cf}, .w = {w}, .h = {h} }}, '
            f'.data_size = sizeof({name}_data), .data = {name}_data }};\n'
            f'const int {name}_x = {x0}, {name}_y = {y0};\n')

parts = ['#include "lvgl.h"\n#if LV_COLOR_DEPTH != 16 || LV_COLOR_16_SWAP\n#error Unsupported LVGL pixel format\n#endif\n']
for name, file, mask in [('base','neutral',None),('half','eyes-half',eyes),
                          ('closed','blink',eyes),('small','talk-small',mouth),
                          ('open','talk-open',mouth)]:
    parts.append(emit('hq_'+name, file, mask))
(root/'firmware/src/assets.c').write_text('\n'.join(parts), encoding='ascii')
