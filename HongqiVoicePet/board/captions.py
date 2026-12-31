"""Render Unicode captions using the Windows fonts already on the PC."""

import ctypes as C
from ctypes import wintypes as W

import numpy as np


WIDTH = 288
MAX_HEIGHT = 162
STRIDE = WIDTH // 4  # LVGL alpha-2bpp, most significant pixel first
ROWS_PER_PACKET = (1024 - 3) // STRIDE


class BitmapInfo(C.Structure):
    _fields_ = [
        ('size', W.DWORD), ('width', W.LONG), ('height', W.LONG),
        ('planes', W.WORD), ('bits', W.WORD), ('compression', W.DWORD),
        ('image_size', W.DWORD), ('x_resolution', W.LONG), ('y_resolution', W.LONG),
        ('colors_used', W.DWORD), ('important_colors', W.DWORD),
    ]


def _bind(dll, name, result, *args):
    function = getattr(dll, name)
    function.restype = result
    function.argtypes = args
    return function


_gdi = C.WinDLL('gdi32', use_last_error=True)
_user = C.WinDLL('user32', use_last_error=True)
_create_dc = _bind(_gdi, 'CreateCompatibleDC', W.HDC, W.HDC)
_create_bitmap = _bind(_gdi, 'CreateDIBSection', W.HBITMAP, W.HDC, C.POINTER(BitmapInfo),
                      W.UINT, C.POINTER(C.c_void_p), W.HANDLE, W.DWORD)
_create_font = _bind(_gdi, 'CreateFontW', W.HFONT, *([C.c_int] * 5),
                     *([W.DWORD] * 8), W.LPCWSTR)
_select = _bind(_gdi, 'SelectObject', W.HGDIOBJ, W.HDC, W.HGDIOBJ)
_delete = _bind(_gdi, 'DeleteObject', W.BOOL, W.HGDIOBJ)
_delete_dc = _bind(_gdi, 'DeleteDC', W.BOOL, W.HDC)
_text_color = _bind(_gdi, 'SetTextColor', W.DWORD, W.HDC, W.DWORD)
_background_mode = _bind(_gdi, 'SetBkMode', C.c_int, W.HDC, C.c_int)
_flush = _bind(_gdi, 'GdiFlush', W.BOOL)
_draw_text = _bind(_user, 'DrawTextW', C.c_int, W.HDC, W.LPCWSTR, C.c_int,
                   C.POINTER(W.RECT), W.UINT)


def render(text):
    text = ' '.join(text.split())[:92]
    if not text:
        return np.zeros((1, STRIDE), dtype=np.uint8)

    dc = _create_dc(None)
    if not dc:
        raise C.WinError(C.get_last_error())
    info = BitmapInfo(C.sizeof(BitmapInfo), WIDTH, -MAX_HEIGHT, 1, 32)
    pixels = C.c_void_p()
    bitmap = font = None
    try:
        bitmap = _create_bitmap(dc, C.byref(info), 0, C.byref(pixels), None, 0)
        # DEFAULT_CHARSET and ANTIALIASED_QUALITY allow grayscale CJK font fallback.
        font = _create_font(-20, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 4, 0,
                            'Microsoft YaHei UI')
        if not bitmap or not font:
            raise C.WinError(C.get_last_error())
        _select(dc, bitmap)
        _select(dc, font)
        _text_color(dc, 0xffffff)
        _background_mode(dc, 1)  # transparent
        flags = 0x10 | 0x800  # DT_WORDBREAK | DT_NOPREFIX
        rect = W.RECT(0, 0, WIDTH, MAX_HEIGHT)
        height = _draw_text(dc, text, -1, C.byref(rect), flags | 0x400)  # DT_CALCRECT
        rect = W.RECT(0, 0, WIDTH, MAX_HEIGHT)
        if height > MAX_HEIGHT:
            flags |= 0x40000  # DT_END_ELLIPSIS
        height = min(MAX_HEIGHT, max(1, height))
        C.memset(pixels, 0, WIDTH * MAX_HEIGHT * 4)
        _draw_text(dc, text, -1, C.byref(rect), flags)
        _flush()
        rgb = np.ctypeslib.as_array((C.c_uint8 * (WIDTH * height * 4)).from_address(pixels.value))
        levels = (rgb.reshape(height, WIDTH, 4)[:, :, 1] >> 6).reshape(height, STRIDE, 4)
        return (levels[:, :, 0] << 6) | (levels[:, :, 1] << 4) | (levels[:, :, 2] << 2) | levels[:, :, 3]
    finally:
        _delete_dc(dc)
        if bitmap:
            _delete(bitmap)
        if font:
            _delete(font)


def frames(channel, text):
    bitmap = render(text)
    for row in range(0, len(bitmap), ROWS_PER_PACKET):
        yield bytes((channel, row, len(bitmap))) + bitmap[row:row + ROWS_PER_PACKET].tobytes()
