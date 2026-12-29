"""Bake the Godot text_style material into flat bitmap glyphs."""
from bisect import bisect_right
from functools import lru_cache
from math import sin
from pathlib import Path
import re
import unicodedata

from PIL import Image, ImageDraw, ImageFilter, ImageFont

from loc_arabic import unwrap_mark, visual_line
from loc_font_assets import FALLBACKS, LocaleFont, draw_mask, font_coverage, godot_face
from make_desert_stage_assets import particle_resource, particle_values, sub_id


@lru_cache(maxsize=None)
def bitmap_font(path, size):
    return ImageFont.truetype(str(path), size, layout_engine=ImageFont.Layout.BASIC)


@lru_cache(maxsize=None)
def locale_font(lang):
    return LocaleFont(lang, menu=True)


@lru_cache(maxsize=None)
def scene_glyph(font_path, font_size, lang, char):
    face = font_path
    offset = 0
    if ord(char) not in font_coverage(face):
        intl = godot_face("IntlFallback")
        if lang == "ar":
            glyph = locale_font(lang).glyph(char)
            return glyph.mask, glyph.x, glyph.y - 9, glyph.advance
        if ord(char) in font_coverage(intl):
            face = intl
        else:
            assert lang in FALLBACKS, (lang, char)
            face = locale_font(lang).face(char).path
            offset = -1
    font = bitmap_font(face, font_size)
    mask, x, y = draw_mask(font, char)
    return mask, x, y + offset, max(1, round(font.getlength(char)))


def line_glyphs(font, lang, text):
    """Return advance width and positioned masks, including spaces for reveal timing."""
    visual = visual_line(text) if lang == "ar" else text
    pen = 0
    glyphs = []
    for i, char in enumerate(visual):
        mask, x, y, advance = scene_glyph(Path(font.path), font.size, lang, char)
        glyphs.append((mask, x + pen, y))
        pen += advance
        if lang == "ar" and ord(char) >= 127 and i + 1 < len(visual):
            left = unicodedata.name(unwrap_mark(char)[0], "")
            right = unicodedata.name(unwrap_mark(visual[i + 1])[0], "")
            if not (left.endswith(("MEDIAL FORM", "FINAL FORM")) and
                    right.endswith(("INITIAL FORM", "MEDIAL FORM"))):
                pen += 2
    return pen, glyphs


def text_style(label, resources):
    material_id = sub_id(label["material"])
    body = resources[f'sub_resource type="ShaderMaterial" id="{material_id}"']
    material = dict(re.findall(r"^shader_parameter/(\w+) = (.+)$", body, re.M))
    front = particle_resource(resources, "GradientTexture2D", material["front_tex"])
    gradient = particle_resource(resources, "Gradient", front["gradient"])
    assert gradient["interpolation_mode"] == "1"  # Constant colour bands.
    assert particle_values(front["fill_from"]) == (0, 1)
    assert particle_values(front["fill_to"]) == (0, 0)
    stops = particle_values(gradient["offsets"])
    colors = tuple(round(channel * 255) for channel in particle_values(gradient["colors"]))
    bands = [colors[i:i + 4] for i in range(0, len(colors), 4)]
    depth = round(-sin(float(material["angle"])) * float(material["thickness"]))
    return stops, bands, depth


def bake_text_line(text, font, size, top, stops, bands, depth, *, left=0):
    """Bake the shader's glyph-local bands and raised black edge at 1:1."""
    masks = []
    for i, char in enumerate(text):
        glyph = Image.new("L", size)
        draw = ImageDraw.Draw(glyph)
        draw.fontmode = "1"
        draw.text((left + round(font.getlength(text[:i])), top), char, font=font, fill=255)
        bbox = glyph.getbbox()
        if not bbox:
            continue
        masks.append((glyph.crop(bbox), bbox[0], bbox[1]))
    return shade_glyphs(masks, size, stops, bands, depth)


def shade_glyphs(masks, size, stops, bands, depth, *, outline_radius=1):
    face = Image.new("RGBA", size)
    coverage = Image.new("L", size)
    for mask, x, y in masks:
        for row in range(mask.height):
            # The Godot material samples the ramp from the bottom of each glyph.
            t = 1 - (row + 0.5) / mask.height
            band = bands[bisect_right(stops, t) - 1]
            face.paste(band, (x, y + row, x + mask.width, y + row + 1),
                       mask.crop((0, row, mask.width, row + 1)))
        coverage.paste(mask, (x, y), mask)
    result = Image.new("RGBA", size)
    if outline_radius:
        result.paste((0, 0, 0, 255), (0, 0, *size),
                     coverage.filter(ImageFilter.MaxFilter(2 * outline_radius + 1)))
    for x in range(1, depth + 1):
        result.paste((0, 0, 0, 255), (x, 0, x + size[0], size[1]), coverage)
    result.alpha_composite(face)
    return result
