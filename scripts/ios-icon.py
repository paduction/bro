"""Makes the iPhone app icon (ios/Bro/Resources/Assets.xcassets/AppIcon.appiconset)
from the macOS icon's master: the same logo on the same light background,
full square (iOS rounds the corners itself), opaque, 1024 px. And the logo
alone (BroGlyph.imageset: the welcome tour, À propos) from the logo's master.

Run after scripts/render-branding.sh: python3 scripts/ios-icon.py
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
MASTER = ROOT / 'app/branding/masters/icon.png'
LOGO = ROOT / 'app/branding/masters/logo.png'
ASSETS = ROOT / 'ios/Bro/Resources/Assets.xcassets'
OUT = ASSETS / 'AppIcon.appiconset/AppIcon.png'
GLYPH_WIDTH = 104  # points
BACKGROUND = (248, 248, 249, 255)  # #F8F8F9, as app/branding/logo.py


def main():
    master = Image.open(MASTER).convert('RGBA')
    size = master.size[0]
    lit = Image.new('RGBA', master.size, BACKGROUND)
    lit.alpha_composite(master)
    # Only the logo: the macOS squircle's edge would show in
    # the corners iOS rounds differently. A soft edge hides the seam.
    mask = Image.new('L', master.size, 0)
    inset = round(size * 0.17)
    ImageDraw.Draw(mask).rounded_rectangle(
        (inset, inset, size - inset, size - inset), radius=size * 0.12, fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(size * 0.03))
    icon = Image.new('RGBA', master.size, BACKGROUND)
    icon.paste(lit, (0, 0), mask)
    icon = icon.convert('RGB').resize((1024, 1024), Image.LANCZOS)
    icon.save(OUT, optimize=True)
    print(OUT.relative_to(ROOT))

    # The logo cut to its edges, at 1x, 2x, 3x.
    logo = Image.open(LOGO).convert('RGBA')
    logo = logo.crop(logo.getchannel('A').getbbox())
    for scale in (1, 2, 3):
        width = GLYPH_WIDTH * scale
        height = round(width * logo.height / logo.width)
        path = ASSETS / f'BroGlyph.imageset/BroGlyph@{scale}x.png'
        logo.resize((width, height), Image.LANCZOS).save(path, optimize=True)
        print(path.relative_to(ROOT))


if __name__ == '__main__':
    main()
