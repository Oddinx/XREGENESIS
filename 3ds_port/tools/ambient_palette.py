"""Bake the Intro Stage's base lighting into RGBA artwork before packing."""

# Straight multiply of 0.60 matched the reference on an emulator. The 3DS LCD
# lifts dark values, so a gamma above 1 deepens the darks while keeping the
# bright end close to the old result.
AMBIENT_SCALE = 0.60
AMBIENT_GAMMA = 1.4

_AMBIENT_RGB = tuple(round(255 * AMBIENT_SCALE * (value / 255) ** AMBIENT_GAMMA) for value in range(256))
_AMBIENT_RGBA = _AMBIENT_RGB * 3 + tuple(range(256))

def bake_ambient(atlas):
    """Darken the RGB channels with the ambient curve, preserving every alpha value."""
    return atlas.point(_AMBIENT_RGBA)
