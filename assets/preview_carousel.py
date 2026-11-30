"""
Generates a high-resolution visual preview of the 5-stage Carousel display
(exact pixel layout + simulated 0.6mm white PLA diffuser preview) before flashing.
Output: hardware/renders/05_carousel_preview.png
"""

from __future__ import annotations

import colorsys
from pathlib import Path
import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
OUT_PATH = ROOT / "hardware" / "renders" / "05_carousel_preview.png"

W, H = 32, 8

# ----------------------------------------------------------------------------
# Fonts (matching planned C++ firmware bitmaps pixel-for-pixel)
# ----------------------------------------------------------------------------
AEDL_6X8 = {
    "A": [
        "011110",
        "111111",
        "110011",
        "110011",
        "111111",
        "111111",
        "110011",
        "110011",
    ],
    "E": [
        "111111",
        "111111",
        "110000",
        "111110",
        "111110",
        "110000",
        "111111",
        "111111",
    ],
    "D": [
        "111110",
        "111111",
        "110011",
        "110011",
        "110011",
        "110011",
        "111111",
        "111110",
    ],
    "L": [
        "110000",
        "110000",
        "110000",
        "110000",
        "110000",
        "110000",
        "111111",
        "111111",
    ],
}

DIGITS_4X7 = {
    "0": ["1111", "1001", "1001", "1001", "1001", "1001", "1111"],
    "1": ["0010", "0110", "0010", "0010", "0010", "0010", "0111"],
    "2": ["1111", "0001", "0001", "1111", "1000", "1000", "1111"],
    "3": ["1111", "0001", "0001", "0111", "0001", "0001", "1111"],
    "4": ["1001", "1001", "1001", "1111", "0001", "0001", "0001"],
    "5": ["1111", "1000", "1000", "1111", "0001", "0001", "1111"],
    "6": ["1111", "1000", "1000", "1111", "1001", "1001", "1111"],
    "7": ["1111", "0001", "0001", "0010", "0010", "0010", "0010"],
    "8": ["1111", "1001", "1001", "1111", "1001", "1001", "1111"],
    "9": ["1111", "1001", "1001", "1111", "0001", "0001", "1111"],
    "C": ["1111", "1000", "1000", "1000", "1000", "1000", "1111"],
    "-": ["0000", "0000", "0000", "1110", "0000", "0000", "0000"],
    "/": ["001", "001", "010", "010", "010", "100", "100"],
}

DIGITS_3X5 = {
    "0": ["111", "101", "101", "101", "111"],
    "1": ["010", "110", "010", "010", "111"],
    "2": ["111", "001", "111", "100", "111"],
    "3": ["111", "001", "111", "001", "111"],
    "4": ["101", "101", "111", "001", "001"],
    "5": ["111", "100", "111", "001", "111"],
    "6": ["111", "100", "111", "101", "111"],
    "7": ["111", "001", "010", "010", "010"],
    "8": ["111", "101", "111", "101", "111"],
    "9": ["111", "101", "111", "001", "111"],
}

# Proportional mixed-case 8-row tall font (rows 0..6 body/ascenders, row 7 descenders)
MIXED_FONT = {
    " ": ["00", "00", "00", "00", "00", "00", "00", "00"],
    "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001", "00000"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100", "00000"],
    "A": ["0110", "1001", "1001", "1111", "1001", "1001", "1001", "0000"],
    "E": ["1111", "1000", "1000", "1110", "1000", "1000", "1111", "0000"],
    "D": ["1110", "1001", "1001", "1001", "1001", "1001", "1110", "0000"],
    "L": ["1000", "1000", "1000", "1000", "1000", "1000", "1111", "0000"],
    "a": ["0000", "0000", "0110", "0001", "0111", "1001", "0111", "0000"],
    "b": ["1000", "1000", "1110", "1001", "1001", "1001", "1110", "0000"],
    "c": ["0000", "0000", "0111", "1000", "1000", "1000", "0111", "0000"],
    "e": ["0000", "0000", "0110", "1001", "1111", "1000", "0111", "0000"],
    "g": ["0000", "0000", "0111", "1001", "1001", "0111", "0001", "0110"],
    "i": ["0", "1", "0", "1", "1", "1", "1", "0"],
    "l": ["11", "01", "01", "01", "01", "01", "11", "00"],
    "m": ["00000", "00000", "11010", "10101", "10101", "10101", "10101", "00000"],
    "n": ["0000", "0000", "1110", "1001", "1001", "1001", "1001", "0000"],
    "o": ["0000", "0000", "0110", "1001", "1001", "1001", "0110", "0000"],
    "r": ["0000", "0000", "1011", "1100", "1000", "1000", "1000", "0000"],
    "s": ["0000", "0000", "0111", "1000", "0110", "0001", "1110", "0000"],
    "t": ["010", "010", "111", "010", "010", "010", "001", "000"],
    "u": ["0000", "0000", "1001", "1001", "1001", "1001", "0111", "0000"],
}

# 8x8 Weather icons (color keyed)
ICON_PAL = {
    ".": (0, 0, 0),
    "Y": (255, 205, 30),   # Sun gold
    "O": (255, 115, 15),   # Sun ray orange
    "W": (224, 242, 254),  # Cloud top ice-white
    "G": (75, 145, 235),   # Cloud shadow sky-blue (pops on white diffuser!)
    "B": (14, 165, 233),   # Rain sky-blue
    "I": (125, 211, 252),  # Snow ice-blue
    "F": (130, 175, 210),  # Fog mist
    "Z": (250, 204, 21),   # Lightning
}

WEATHER_ICONS = {
    "Sunny (晴)": [
        "..O..O..",
        ".O.YY.O.",
        "..YYYY..",
        "OYYYYYYO",
        "OYYYYYYO",
        "..YYYY..",
        ".O.YY.O.",
        "..O..O..",
    ],
    "Partly Cloudy (多云)": [
        ".O.YY...",
        "O.YYYY..",
        ".YYYYWW.",
        "..WWWWWW",
        ".WWWWWWW",
        ".GGGGGGG",
        "........",
        "........",
    ],
    "Cloudy (阴)": [
        "........",
        "..WWW...",
        ".WWWWW..",
        "WWWWWWWW",
        "WWWWWWWW",
        "GGGGGGGG",
        "........",
        "........",
    ],
    "Rain (雨)": [
        "..WWW...",
        ".WWWWW..",
        "WWWWWWWW",
        "GGGGGGGG",
        "........",
        ".B..B..B",
        "B..B..B.",
        "........",
    ],
    "Snow (雪)": [
        "..WWW...",
        ".WWWWW..",
        "GGGGGGGG",
        "........",
        ".I...I..",
        "...I...I",
        ".I...I..",
        "........",
    ],
    "Thunder (雷雨)": [
        "..WWW...",
        ".WWWWW..",
        "GGGGGGGG",
        "...ZZ...",
        "..ZZ....",
        "...ZZ...",
        "..Z.....",
        "........",
    ],
    "Fog (雾霾)": [
        "........",
        ".FFFFFF.",
        "........",
        "FFFFFF..",
        "........",
        "..FFFFFF",
        "........",
        ".FFFFF..",
    ],
}


def pastel_rainbow(x: int, y: int, phase: float, sat: float = 0.48) -> tuple[int, int, int]:
    """Wide-spaced low-saturation rainbow (~90 deg across 32 cols -> <=3 key hues on screen)."""
    h = ((x * 2 + y * 1) / 255.0 + phase) % 1.0
    r, g, b = colorsys.hsv_to_rgb(h, sat, 1.0)
    return int(r * 255), int(g * 255), int(b * 255)


def make_blank() -> np.ndarray:
    return np.zeros((H, W, 3), dtype=np.uint8)


def draw_bitmap(fb: np.ndarray, x0: int, y0: int, rows: list[str], color_fn) -> None:
    for r, row_str in enumerate(rows):
        for c, ch in enumerate(row_str):
            if ch != "0" and ch != ".":
                px, py = x0 + c, y0 + r
                if 0 <= px < W and 0 <= py < H:
                    fb[py, px] = color_fn(px, py, ch)


def render_slide_1() -> np.ndarray:
    fb = make_blank()
    xs = [1, 9, 17, 25]
    for ch, x0 in zip("AEDL", xs):
        draw_bitmap(fb, x0, 0, AEDL_6X8[ch], lambda x, y, _: pastel_rainbow(x, y, 0.02, 0.48))
    return fb


def render_slide_2(scroll_x: int = 8) -> np.ndarray:
    fb = make_blank()
    text = "Welcome To Actual Electronic Design Lab"
    cx = 2 - scroll_x
    for ch in text:
        g = MIXED_FONT[ch]
        w = len(g[0])
        draw_bitmap(fb, cx, 0, g, lambda x, y, _: pastel_rainbow(x, y, 0.14, 0.48))
        cx += w + 1
    return fb


def render_slide_3() -> np.ndarray:
    fb = make_blank()
    c_main = (250, 250, 250)
    c_sec = (0, 140, 255)
    for digit, x0 in [("2", 1), ("3", 6), ("4", 13), ("5", 18)]:
        draw_bitmap(fb, x0, 0, DIGITS_4X7[digit], lambda x, y, _: c_main)
    for py in (1, 2, 4, 5):
        fb[py, 11] = c_sec
    draw_bitmap(fb, 24, 2, DIGITS_3X5["4"], lambda x, y, _: c_sec)
    draw_bitmap(fb, 28, 2, DIGITS_3X5["9"], lambda x, y, _: c_sec)
    return fb


def render_slide_4() -> np.ndarray:
    fb = make_blank()
    c_main = (255, 175, 45)
    c_slash = (56, 189, 248)
    draw_bitmap(fb, 3, 0, DIGITS_4X7["1"], lambda x, y, _: c_main)
    draw_bitmap(fb, 8, 0, DIGITS_4X7["1"], lambda x, y, _: c_main)
    draw_bitmap(fb, 14, 0, DIGITS_4X7["/"], lambda x, y, _: c_slash)
    draw_bitmap(fb, 19, 0, DIGITS_4X7["2"], lambda x, y, _: c_main)
    draw_bitmap(fb, 24, 0, DIGITS_4X7["6"], lambda x, y, _: c_main)
    return fb


def render_slide_5(icon_name: str = "Cloudy (阴)", temp_str: str = "12") -> np.ndarray:
    fb = make_blank()
    draw_bitmap(fb, 1, 0, WEATHER_ICONS[icon_name], lambda x, y, ch: ICON_PAL[ch])
    c_temp = (45, 220, 155)
    x = 12
    for ch in temp_str:
        w = len(DIGITS_4X7[ch][0])
        draw_bitmap(fb, x, 0, DIGITS_4X7[ch], lambda px, py, _: c_temp)
        x += w + 1
    # Degree symbol 2x2 at y=0..1
    fb[0, x] = c_temp
    fb[0, x + 1] = c_temp
    fb[1, x] = c_temp
    fb[1, x + 1] = c_temp
    x += 3
    draw_bitmap(fb, x, 0, DIGITS_4X7["C"], lambda px, py, _: c_temp)
    return fb


def draw_panel_strip(fb: np.ndarray, cell_px: int = 24, diffused: bool = False) -> Image.Image:
    """Render an 8x32 frame either as crisp pixel cells or simulated 0.6mm PLA diffuser."""
    gap = 2
    pad = 12
    img_w = W * cell_px + 2 * pad
    img_h = H * cell_px + 2 * pad
    im = Image.new("RGB", (img_w, img_h), (28, 32, 38) if not diffused else (228, 232, 236))
    draw = ImageDraw.Draw(im)

    if not diffused:
        for y in range(H):
            for x in range(W):
                r, g, b = [int(v) for v in fb[y, x]]
                col = (r, g, b) if (r or g or b) else (42, 47, 56)
                x0 = pad + x * cell_px + gap // 2
                y0 = pad + y * cell_px + gap // 2
                draw.rectangle([x0, y0, x0 + cell_px - gap, y0 + cell_px - gap], fill=col)
    else:
        # Simulate white PLA diffuser + slight adjacent scatter
        glow = Image.new("RGB", (img_w, img_h), (218, 222, 226))
        gdraw = ImageDraw.Draw(glow)
        for y in range(H):
            for x in range(W):
                r, g, b = [int(v) for v in fb[y, x]]
                if r or g or b:
                    # Brighten slightly against light diffuser
                    col = (min(255, int(r * 0.95 + 20)), min(255, int(g * 0.95 + 20)), min(255, int(b * 0.95 + 20)))
                    x0 = pad + x * cell_px + 2
                    y0 = pad + y * cell_px + 2
                    gdraw.rectangle([x0, y0, x0 + cell_px - 4, y0 + cell_px - 4], fill=col)
        im = glow.filter(ImageFilter.GaussianBlur(radius=2.2))
        # Overlay subtle 8x32 physical grid lines
        d2 = ImageDraw.Draw(im)
        for x in range(W + 1):
            gx = pad + x * cell_px
            d2.line([(gx, pad), (gx, pad + H * cell_px)], fill=(205, 210, 216), width=1)
        for y in range(H + 1):
            gy = pad + y * cell_px
            d2.line([(pad, gy), (pad + W * cell_px, gy)], fill=(205, 210, 216), width=1)
    return im


def load_font(size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    for path in [
        r"C:\Windows\Fonts\msyhbd.ttc",
        r"C:\Windows\Fonts\msyh.ttc",
        r"C:\Windows\Fonts\simhei.ttf",
    ]:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main() -> None:
    OUT_PATH.parent.mkdir(parents=True, exist_ok=True)
    slides = [
        ("1. AEDL 大字（低饱和度彩虹色轮滚动 · 30s）", render_slide_1()),
        ("2. Welcome To Actual Electronic Design Lab（低饱和彩虹慢速滚动 · 2轮）", render_slide_2(scroll_x=34)),
        ("3. 时间带秒钟（4×7大字 + 3×5小秒 + 同频冒号 · 10s）", render_slide_3()),
        ("4. 日期月日显示（4×7等宽 · 10s）", render_slide_4()),
        ("5. 西安实时天气（8×8图标 + 温度，当前实测阴 12°C · 10s）", render_slide_5("Cloudy (阴)", "12")),
    ]

    f_title = load_font(22)
    f_sub = load_font(16)

    margin = 28
    row_h = 265
    canvas_w = 1660
    canvas_h = 110 + len(slides) * row_h + 235
    sheet = Image.new("RGB", (canvas_w, canvas_h), (244, 247, 250))
    draw = ImageDraw.Draw(sheet)

    draw.text((margin, 24), "8×32 像素时钟轮播效果预览（已按旋转 180° 后正视方向绘制）", fill=(15, 23, 42), font=load_font(28))
    draw.text((margin, 64), "左侧为原始像素排布，右侧为 0.6mm 白色 PLA 面板透光扩散模拟效果", fill=(71, 85, 105), font=f_sub)

    y_cur = 110
    for title, fb in slides:
        draw.text((margin, y_cur), title, fill=(30, 41, 59), font=f_title)
        im_raw = draw_panel_strip(fb, cell_px=24, diffused=False)
        im_diff = draw_panel_strip(fb, cell_px=24, diffused=True)
        sheet.paste(im_raw, (margin, y_cur + 36))
        sheet.paste(im_diff, (margin + im_raw.width + 24, y_cur + 36))
        y_cur += row_h

    # Bottom strip: all 7 weather icons gallery
    draw.text((margin, y_cur + 8), "附：内置 7 种天气 8×8 图标样式预览", fill=(30, 41, 59), font=f_title)
    x_icon = margin
    for name, rows in WEATHER_ICONS.items():
        box = Image.new("RGB", (8 * 16 + 16, 8 * 16 + 16), (28, 32, 38))
        bdraw = ImageDraw.Draw(box)
        for r, row_str in enumerate(rows):
            for c, ch in enumerate(row_str):
                col = ICON_PAL[ch] if ch != "." else (42, 47, 56)
                x0 = 8 + c * 16 + 1
                y0 = 8 + r * 16 + 1
                bdraw.rectangle([x0, y0, x0 + 13, y0 + 13], fill=col)
        sheet.paste(box, (x_icon, y_cur + 46))
        draw.text((x_icon + 4, y_cur + 46 + box.height + 6), name, fill=(51, 65, 85), font=f_sub)
        x_icon += box.width + 26

    sheet.save(OUT_PATH)
    print("Saved preview:", OUT_PATH)


if __name__ == "__main__":
    main()
