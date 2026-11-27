"""Regenerate the Open Sans raster labels used by the menu shaders."""
from pathlib import Path
import sys

from PIL import Image, ImageDraw, ImageFont

SCALE = 2
FONT_DIR = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("/usr/share/fonts/truetype/open-sans")
output = Path(__file__).resolve().parents[1] / "mod" / "ZZZ_FormShading" / "MenuLabels.png"
image = Image.new("L", (336 * SCALE, 494 * SCALE))
canvas = ImageDraw.Draw(image)


def label(value, x, y, size, weight="Semibold", anchor="lt"):
    font = ImageFont.truetype(str(FONT_DIR / f"OpenSans-{weight}.ttf"), size * SCALE)
    canvas.text((x * SCALE, y * SCALE), value, font=font, fill=255, anchor=anchor)


label("Form Shading and Color", 18, 16, 19, "Bold")
label("Form shading", 26, 62, 15)
label("Shading View", 26, 102, 15)
label("Intensity", 18, 139, 14)
label("Directional light", 18, 187, 14)
label("Grazing angle", 18, 235, 14)
label("Color", 18, 293, 15, "Bold")
label("Saturation", 18, 320, 14)
label("Contrast", 18, 368, 14)
label("Reset sliders", 28, 430, 13)
for index, glyph in enumerate("0123456789."):
    label(glyph, index * 11 + 5.5, 487, 13, anchor="ms")
image.save(output, optimize=True)
