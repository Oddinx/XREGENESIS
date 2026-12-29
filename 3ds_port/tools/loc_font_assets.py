"""Rasterize only the glyphs referenced by a locale's prepared text."""
import os
import re
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

from fontTools.ttLib import TTFont
from PIL import Image, ImageDraw, ImageFont

from loc_arabic import unwrap_mark

ROOT = Path(__file__).resolve().parents[1]
FONTS = ROOT.parent / "Regenesisresources/assets/fonts"
FONT_SIZES = {"ru": 8, "zh": 11, "ja": 11, "ko": 11, "ar": 12}
FALLBACKS = {"ru": "RuFallback", "zh": "CJKFallback", "ja": "JPFallback",
             "ko": "KRFallback", "ar": "ArFallback"}
SYSTEM_FONTS = {"zh": ("msyh.ttc", "simsun.ttc"), "ja": ("meiryo.ttc", "NotoSansJP-VF.ttf")}


@dataclass
class BitmapGlyph:
    mask: Image.Image
    x: int
    y: int
    advance: int


@lru_cache(maxsize=None)
def font_coverage(path):
    with TTFont(path, fontNumber=0, lazy=True) as font:
        return frozenset(font.getBestCmap())


def godot_face(name):
    text = (FONTS / f"{name}.tres").read_text(encoding="utf-8")
    return FONTS / re.search(r'path="res://assets/fonts/([^"]+)"', text)[1]


def faces_for(lang):
    primary = FALLBACKS[lang]
    fallback = [primary] + [name for name in FALLBACKS.values() if name != primary] + ["IntlFallback"]
    fonts = [godot_face(name) for name in fallback]
    system_dir = Path(os.environ.get("WINDIR", "C:/Windows")) / "Fonts"
    override = os.environ.get(f"XREGENESIS_{lang.upper()}_FONT")
    if override:
        fonts.append(Path(override))
    fonts.extend(system_dir / name for name in SYSTEM_FONTS.get(lang, ()))
    return [path for path in fonts if path.is_file()]


def draw_mask(font, char):
    left, top, right, bottom = font.getbbox(char, anchor="ls")
    mask = Image.new("L", (max(1, right - left), max(1, bottom - top)))
    draw = ImageDraw.Draw(mask)
    draw.fontmode = "1"
    draw.text((-left, -top), char, font=font, fill=255, anchor="ls")
    bounds = mask.getbbox()
    if not bounds:
        return Image.new("L", (0, 0)), 0, 0
    return mask.crop(bounds), left + bounds[0], top + bounds[1]


class LocaleFont:
    def __init__(self, locale, *, menu=False):
        self.locale = locale
        self.menu = menu
        self.base = ImageFont.truetype(str(FONTS / "MegamaxJones.ttf"), 8, layout_engine=ImageFont.Layout.BASIC)
        self.faces = faces_for(locale) if locale in FONT_SIZES else []
        self.bitmaps = {}
        self.loaded = {}
        self.system_used = set()

    def face(self, char):
        if ord(char) < 127:
            return self.base
        for path in self.faces:
            if ord(char) in font_coverage(path):
                if path.parent != FONTS:
                    self.system_used.add(path.name)
                if path not in self.loaded:
                    self.loaded[path] = ImageFont.truetype(
                        str(path), FONT_SIZES[self.locale], layout_engine=ImageFont.Layout.BASIC)
                return self.loaded[path]
        raise ValueError(f"Missing {self.locale.upper()} glyph U+{ord(char):04X} {char!r}; "
                         f"provide a supplemental face with XREGENESIS_{self.locale.upper()}_FONT")

    def glyph(self, char):
        if char in self.bitmaps:
            return self.bitmaps[char]
        base, mark = unwrap_mark(char)
        font = self.face(base)
        mask, x, y = draw_mask(font, base)
        if mark:
            dot, _, _ = draw_mask(font, mark)
            combined = Image.new("L", (max(mask.width, dot.width), mask.height + dot.height))
            combined.paste(dot, ((combined.width - dot.width) // 2, 0))
            combined.paste(mask, ((combined.width - mask.width) // 2, dot.height))
            x -= (combined.width - mask.width) // 2
            y -= dot.height
            mask = combined
        spacing = 1 if font is self.base and not self.menu else 0
        baseline = 9 - int(self.menu)
        advance = max(1, round(font.getlength(base)) + spacing)
        glyph = BitmapGlyph(mask, x, y + baseline, advance)
        self.bitmaps[char] = glyph
        return glyph

    def __getitem__(self, char):
        return self.glyph(char).advance

    def width(self, text):
        return sum(self[char] for char in text)


def pack_glyphs(glyphs, width, height):
    x = y = 1
    shelf = 0
    rectangles = {}
    for char, glyph in sorted(glyphs.items(), key=lambda entry: (-entry[1].mask.height, entry[0])):
        w, h = glyph.mask.size
        if x + w >= width:
            x, y, shelf = 1, y + shelf, 0
        if w + 2 > width or y + h >= height:
            return None
        rectangles[char] = (x, y, w, h)
        x += w + 2
        shelf = max(shelf, h + 2)
    return rectangles


def export_loc_font(lang, chars, font, tex3ds):
    from make_water_stage_assets import export_texture

    glyphs = {char: font.glyph(char) for char in sorted(chars) if ord(char) >= 127}
    sizes = sorted(((x, y) for x in (32, 64, 128, 256, 512, 1024) for y in (32, 64, 128, 256, 512, 1024)),
                   key=lambda size: (size[0] * size[1], max(size)))
    for width, height in sizes:
        rects = pack_glyphs(glyphs, width, height)
        if rects is not None:
            break
    else:
        raise ValueError(f"{lang}: glyphs exceed a single 1024x1024 atlas")

    atlas = Image.new("RGBA", (width, height))
    metrics = []
    for char, glyph in glyphs.items():
        x, y, w, h = rects[char]
        assert 0 < x < x + w < width and 0 < y < y + h < height, (lang, char, rects[char])
        tile = Image.new("RGBA", glyph.mask.size, (255, 255, 255, 0))
        tile.putalpha(glyph.mask)
        atlas.paste(tile, (x, y))
        metrics.append(f"    {{ 0x{ord(char):X}, {x}, {y}, {w}, {h}, {glyph.x}, {glyph.y}, {glyph.advance} }},\n")
    export_texture(tex3ds, f"font_{lang}", atlas)
    fallback = f", system subset from {', '.join(sorted(font.system_used))}" if font.system_used else ""
    print(f"{lang.upper()}: {len(glyphs)} extra glyphs, {width}x{height}, {width * height * 2 // 1024} KiB linear RAM{fallback}")
    return f"constexpr LocGlyph FONT_{lang.upper()}[] = {{\n{''.join(metrics)}}};\n", width, height
