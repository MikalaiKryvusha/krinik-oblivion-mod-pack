"""Render the pack version once, before bundling. Players need no font install."""
from pathlib import Path
import re
import io


def version_label(release):
    """Typeset the release number at 4x with the trailer's Georgia Bold face."""
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", release):
        raise ValueError("Check release label")
    from PIL import Image, ImageDraw, ImageFont
    canvas = Image.new("RGBA", (640, 144))
    draw = ImageDraw.Draw(canvas)
    for size in range(104, 51, -2):
        font = ImageFont.truetype("C:/Windows/Fonts/georgiab.ttf", size)
        l, t, r, b = font.getbbox(release)
        if r-l <= 610:
            break
    else:
        raise ValueError("Release label too long")
    x, y = (640-l-r)//2, (144-t-b)//2
    draw.text((x+3, y+5), release, font=font, fill=(0, 0, 0, 190), stroke_width=3)
    draw.text((x, y), release, font=font, fill="white")
    output = io.BytesIO()
    canvas.save(output, "PNG")
    return output.getvalue()


def for_release(release):
    # A cached label keeps the isolated Python build independent of Pillow.
    if not re.fullmatch(r"[0-9]+[.][0-9]+[.][0-9]+", release):
        raise ValueError("Check pack version")
    path = Path(__file__).with_name("labels") / (release+".png")
    if path.is_file():
        return path.read_bytes()
    return version_label(release)
