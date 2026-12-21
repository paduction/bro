"""Bro's logo, as used by scripts/rebrand.py.

Sources (from the designer):
  icon.svg  macOS app icon: logo on a light, translucent squircle (1024×1024)
  logo.svg  logo alone, transparent background

scripts/render-branding.sh rasterizes both to masters/*.png (2048 px); every
size here is derived from those masters. After changing an SVG, re-run
render-branding.sh, then scripts/patch.sh.
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

BRANDING_DIR = Path(__file__).resolve().parent
MASTERS_DIR = BRANDING_DIR / 'masters'

# icon.svg's squircle: rx="203" on 1024. Its fill is translucent (30–50 %
# white), which turns gray on a dark Dock, so bitmap icons put it on opaque:
ICON_BACKGROUND = (248, 248, 249)  # #F8F8F9, the gradient's lightest stop
ICON_CORNER_RADIUS = 203 / 1024
MACOS_ICON_MARGIN = 100 / 1024  # macOS < 26 app icon grid: 824 px body


def _master(name):
    return Image.open(MASTERS_DIR / f'{name}.png').convert('RGBA')


def _squircle_mask(size):
    mask = Image.new('L', (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        [0, 0, size - 1, size - 1], radius=ICON_CORNER_RADIUS * size, fill=255)
    return mask


def render_icon(size, macos_grid=False):
    """App icon (logo on its light squircle), opaque, size×size.

    macos_grid: shrink to the macOS < 26 grid and add the usual drop shadow.
    """
    master = _master('icon')
    full = master.size[0]
    plate = Image.new('RGBA', (full, full), ICON_BACKGROUND + (255,))
    plate.putalpha(_squircle_mask(full))
    plate.alpha_composite(master)

    if not macos_grid:
        return plate.resize((size, size), Image.LANCZOS)

    body = round(full * (1 - 2 * MACOS_ICON_MARGIN))
    origin = (full - body) // 2
    canvas = Image.new('RGBA', (full, full), (0, 0, 0, 0))
    shadow = Image.new('L', (full, full), 0)
    shadow.paste(_squircle_mask(body), (origin, origin + round(body * 0.012)))
    shadow = shadow.filter(ImageFilter.GaussianBlur(body * 0.012))
    canvas.paste((0, 0, 0, 90), (0, 0), shadow.point(lambda a: a * 90 // 255))
    canvas.alpha_composite(plate.resize((body, body), Image.LANCZOS),
                           (origin, origin))
    return canvas.resize((size, size), Image.LANCZOS)


def render_logo(size):
    """Logo alone, transparent background, size×size."""
    return _master('logo').resize((size, size), Image.LANCZOS)


def render_logo_mono(size):
    """Black silhouette of the logo, for monochrome contexts."""
    alpha = _master('logo').getchannel('A').point(
        lambda a: 255 if a > 128 else a * 2)
    mono = Image.new('RGBA', alpha.size, (0, 0, 0, 255))
    mono.putalpha(alpha)
    return mono.resize((size, size), Image.LANCZOS)


def logo_svg():
    return (BRANDING_DIR / 'logo.svg').read_text()


def srgb_string(rgb):
    """Icon Composer color notation."""
    return 'srgb:' + ','.join('%.5f' % (c / 255) for c in rgb) + ',1.00000'
