"""Bake the Intro Stage's base lighting into RGBA artwork before packing."""

# Straight multiply of 0.60 matched the reference on an emulator. The 3DS LCD
# lifts dark values, so a gamma above 1 deepens the darks while keeping the
# bright end close to the old result.
AMBIENT_SCALE = 0.60
AMBIENT_GAMMA = 1.4
# The Intro highway needs a gentler display curve to keep the deck readable.
INTRO_BRIDGE_GAMMA = 1.25
INTRO_FOREGROUND_GAIN = 1.12
FIRE_DISPLAY_GAMMA = 1.25
FIRE_DISPLAY_SCALE = 0.78

def dark_water_tint(rgb):
    """Use the Water Stage display curve without altering the authored water hue."""
    luminance = sum(channel * weight for channel, weight in zip(rgb, (0.2126, 0.7152, 0.0722)))
    gain = 0.40 * 0.85 * luminance ** (AMBIENT_GAMMA - 1)
    return tuple(channel * gain for channel in rgb)


def bake_display_curve(atlas, scale=1.0):
    """Apply the 3DS display curve without changing alpha or adding stage lighting."""
    rgb = tuple(round(255 * scale * (value / 255) ** AMBIENT_GAMMA) for value in range(256))
    return atlas.point(rgb * 3 + tuple(range(256)))

def bake_ambient(atlas):
    """Darken the RGB channels with the ambient curve, preserving every alpha value."""
    return bake_display_curve(atlas, AMBIENT_SCALE)


def display_luminance_rgb(rgb, gamma=AMBIENT_GAMMA, scale=AMBIENT_SCALE):
    """Compensate the LCD's lifted midtones while keeping the source hue."""
    r, g, b = rgb
    luminance = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 255
    if luminance == 0:
        return 0, 0, 0
    gain = scale * luminance ** (gamma - 1)
    return round(r * gain), round(g * gain), round(b * gain)


def bake_luminance_curve(image, *, gamma=AMBIENT_GAMMA, scale=AMBIENT_SCALE):
    pixels = image.copy()
    pixels.putdata([(*display_luminance_rgb((r, g, b), gamma, scale), a) if a else (r, g, b, a)
                    for r, g, b, a in image.getdata()])
    return pixels


def bake_fire_display_curve(image):
    return bake_luminance_curve(image, gamma=FIRE_DISPLAY_GAMMA, scale=FIRE_DISPLAY_SCALE)
