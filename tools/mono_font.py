#!/usr/bin/env python3
"""Makes TDisplay_Suite/mono_font.h: Noto Sans Mono Bold as Adafruit GFX fonts (needs Pillow).

    python3 tools/mono_font.py /path/to/NotoSansMono-Bold.ttf
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

SIZES = [(12, range(32, 127)), (14, range(32, 127)), (18, range(32, 127)), (26, range(32, 127)),
         (64, range(43, 59))]          # 64 px: + , - . / 0-9 :
out = ["// Made by tools/mono_font.py from Noto Sans Mono Bold (SIL Open Font License 1.1).",
       "#pragma once"]
for px, chars in SIZES:
    font = ImageFont.truetype(sys.argv[1], px)
    adv = round(font.getlength("0"))
    bits, glyphs = bytearray(), []
    for c in chars:
        im = Image.new("1", (px * 2, px * 2), 0)
        ImageDraw.Draw(im).text((px // 2, px * 3 // 2), chr(c), fill=1, font=font, anchor="ls")
        box = im.getbbox()
        if not box:
            glyphs.append((len(bits), 0, 0, adv, 0, 0))
            continue
        x0, y0, x1, y1 = box
        n = [1 if im.getpixel((x, y)) else 0 for y in range(y0, y1) for x in range(x0, x1)]
        n += [0] * (-len(n) % 8)
        glyphs.append((len(bits), x1 - x0, y1 - y0, adv, x0 - px // 2, y0 - px * 3 // 2))
        bits += bytes(int("".join(map(str, n[i:i + 8])), 2) for i in range(0, len(n), 8))
    out.append(f"const uint8_t Mono{px}Bits[] PROGMEM = {{" + ",".join(map(str, bits)) + "};")
    out.append(f"const GFXglyph Mono{px}Glyphs[] PROGMEM = {{" + ",".join("{%d,%d,%d,%d,%d,%d}" % g for g in glyphs) + "};")
    out.append(f"const GFXfont Mono{px} PROGMEM = {{(uint8_t*)Mono{px}Bits, (GFXglyph*)Mono{px}Glyphs, "
               f"{chars[0]}, {chars[-1]}, {round(px * 1.17)}}};")
    print(px, "advance", adv, "bytes", len(bits))
here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
with open(os.path.join(here, "TDisplay_Suite", "mono_font.h"), "w", encoding="utf-8") as fh:
    fh.write("\n".join(out) + "\n")
