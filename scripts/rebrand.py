#!/usr/bin/env python3
"""Rebrands the Chromium tree as Bro: BRANDING, translated strings and icons.

scripts/patch.sh runs this on top of the patches and commits the result as a
single "[bro-generated]" commit, which scripts/export-patches.sh leaves out.
Everything derives from app/branding/, so a new name or logo only means
editing that folder and re-running scripts/patch.sh.

Usage: rebrand.py <chromium/src>
"""

import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

BRO_ROOT = Path(__file__).resolve().parent.parent
BRANDING_DIR = BRO_ROOT / 'app' / 'branding'
sys.path.insert(0, str(BRANDING_DIR))
import logo  # noqa: E402

PRODUCT_NAME = 'Bro'
# "Chromium" as the product name. "The Chromium Authors" stays: it is the
# copyright attribution. Strings from generated_resources.grd and those in
# KEEP_MESSAGES (such as "made possible by the Chromium open source project")
# are never touched.
PRODUCT_RE = re.compile(r'\bChromium\b(?! Authors)')
# Some translations of those messages say "Chrome" for the product.
TRANSLATED_PRODUCT_RE = re.compile(
    r'\b(?:Google )?Chrome\b(?! Web Store| for Testing)')


def rebrand_branding_file(src):
    shutil.copyfile(BRANDING_DIR / 'BRANDING',
                    src / 'chrome/app/theme/chromium/BRANDING')


# Strings files naming the product, with their translations.
STRINGS = (
    ('chrome/app/chromium_strings.grd',
     'chrome/app/resources/chromium_strings_*.xtb'),
    ('components/components_chromium_strings.grd',
     'components/strings/components_chromium_strings_*.xtb'),
)
# Messages about the Chromium project itself, which stay as they are.
KEEP_MESSAGES = {
    'IDS_VERSION_UI_LICENSE',
    'IDS_VERSION_UI_LICENSE_CHROMIUM',
    'IDS_VERSION_UI_LICENSE_OTHER',
    'IDS_INTERNAL_DEBUG_PAGES_DISABLED_BODY',
}
MESSAGE_RE = re.compile(r'(<message\b[^>]*\bname="([A-Z0-9_]+)".*?</message>)',
                        re.S)


def rebrand_strings(src):
    """Renames the product in the strings files and their translations.

    Translations (.xtb) are keyed by a fingerprint of the English text, so
    every changed message gets a new id; we compute old and new ids with grit
    itself and carry each translation over to its new id.
    """
    sys.path.insert(0, str(src / 'tools/grit'))
    from grit import grd_reader
    from grit.node import message

    def parse(grd):
        root = grd_reader.Parse(str(grd), skip_validation_checks=True)
        ids, kept, sources = [], set(), {grd}
        for node in root.Preorder():
            if isinstance(node, message.MessageNode):
                tid = node.GetCliques()[0].GetMessage().GetId()
                ids.append(tid)
                if node.attrs['name'] in KEEP_MESSAGES:
                    kept.add(tid)
            elif node.name == 'part':
                sources.add(grd.parent / node.attrs['file'])
        return ids, kept, sources

    def rename(match):
        if match.group(2) in KEEP_MESSAGES:
            return match.group(1)
        return PRODUCT_RE.sub(PRODUCT_NAME, match.group(1))

    for grd_path, xtb_glob in STRINGS:
        grd = src / grd_path
        old_ids, kept, sources = parse(grd)
        for path in sources:
            path.write_text(MESSAGE_RE.sub(rename,
                                           path.read_text(encoding='utf-8')),
                            encoding='utf-8')
        new_ids, _, _ = parse(grd)
        assert len(old_ids) == len(new_ids), 'message count changed'
        id_map = {old: new for old, new in zip(old_ids, new_ids) if old != new}

        def rewrite(match):
            tid = match.group(1)
            if tid in kept:
                return match.group(0)
            text = PRODUCT_RE.sub(PRODUCT_NAME, match.group(2))
            if tid in id_map:
                text = TRANSLATED_PRODUCT_RE.sub(PRODUCT_NAME, text)
            return f'<translation id="{id_map.get(tid, tid)}">{text}</translation>'

        xtbs = sorted(src.glob(xtb_glob))
        for xtb in xtbs:
            text = xtb.read_text(encoding='utf-8')
            xtb.write_text(re.sub(r'<translation id="(\d+)">(.*?)</translation>',
                                  rewrite, text, flags=re.S),
                           encoding='utf-8')
        print(f'  {grd.name} : {len(id_map)} messages renommés, '
              f'{len(xtbs)} langues')


def save_png(image, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path, optimize=True)


def rebrand_icons(src):
    theme = src / 'chrome/app/theme'
    branded = theme / 'chromium'
    mac = branded / 'mac'

    # Cross-platform product logos (UI, About page, Linux): logo alone.
    for size in (16, 24, 48, 64, 128, 256):
        save_png(logo.render_logo(size), branded / f'product_logo_{size}.png')
    save_png(logo.render_logo_mono(22), branded / 'product_logo_22_mono.png')
    (branded / 'product_logo.svg').write_text(logo.logo_svg())
    for scale, folder in ((1, 'default_100_percent'), (2, 'default_200_percent')):
        for size in (16, 32):
            save_png(logo.render_logo(size * scale),
                     theme / folder / 'chromium' / f'product_logo_{size}.png')
        for suffix, color in (('', (32, 33, 36)), ('_white', (255, 255, 255))):
            save_png(wordmark(22 * scale, color),
                     theme / folder / 'chromium' /
                     f'product_logo_name_22{suffix}.png')

    # macOS < 26: bitmap app icon. macOS 26+: Icon Composer document.
    appiconset = mac / 'Assets.xcassets/AppIcon.appiconset'
    for size in (16, 32, 64, 128, 256, 512, 1024):
        save_png(logo.render_icon(size, macos_grid=True),
                 appiconset / f'appicon_{size}.png')
    iconset = mac / 'Assets.xcassets/Icon.iconset'  # document badge
    save_png(logo.render_logo(256), iconset / 'icon_256x256.png')
    save_png(logo.render_logo(512), iconset / 'icon_256x256@2x.png')
    write_icon_composer_document(mac / 'AppIcon.icon')
    # Absolute: actool doesn't always resolve a relative path from cwd.
    subprocess.run([sys.executable, 'tools/mac/icons/compile_car.py',
                    str(mac / 'Assets.xcassets')],
                   cwd=src, check=True, stdout=subprocess.DEVNULL)

    # .icns (DMG and legacy uses).
    with tempfile.TemporaryDirectory() as tmp:
        icns_set = Path(tmp) / 'app.iconset'
        for size in (16, 32, 128, 256, 512):
            save_png(logo.render_icon(size, macos_grid=True),
                     icns_set / f'icon_{size}x{size}.png')
        subprocess.run(['iconutil', '-c', 'icns', str(icns_set),
                        '-o', str(mac / 'app.icns')], check=True)

    # Windows: logo alone, as Windows app icons have no plate.
    win = branded / 'win'
    logo.render_logo(256).save(
        win / 'chromium.ico', sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
    for name, size in (('Logo.png', 600), ('SmallLogo.png', 176)):
        # Start-menu tiles: logo at 60%, centered on a transparent square.
        canvas = Image.new('RGBA', (size, size), (0, 0, 0, 0))
        inner = round(size * 0.6)
        canvas.alpha_composite(logo.render_logo(inner),
                               ((size - inner) // 2, (size - inner) // 2))
        save_png(canvas, win / 'tiles' / name)


def wordmark(height, text_color):
    """Logo followed by "Bro", for product_logo_name_22*.png."""
    font = ImageFont.truetype('/System/Library/Fonts/SFNS.ttf',
                              round(height * 0.72))
    font.set_variation_by_name('Semibold')
    gap = round(height * 0.3)
    text_width = round(font.getlength(PRODUCT_NAME))
    image = Image.new('RGBA', (height + gap + text_width, height), (0, 0, 0, 0))
    image.alpha_composite(logo.render_logo(height), (0, 0))
    ImageDraw.Draw(image).text((height + gap, height / 2), PRODUCT_NAME,
                               font=font, fill=text_color + (255,), anchor='lm')
    return image


def write_icon_composer_document(path):
    """macOS 26 icon: light plate, logo.svg as the layer.

    logo.svg drawn at its own size and centered on the 1024 canvas reproduces
    icon.svg's layout exactly; the system adds Liquid Glass and the dark and
    tinted variants.
    """
    shutil.rmtree(path, ignore_errors=True)
    (path / 'Assets').mkdir(parents=True)
    (path / 'Assets/logo.svg').write_text(logo.logo_svg())
    document = {
        'fill': {'solid': logo.srgb_string(logo.ICON_BACKGROUND)},
        'groups': [{
            'layers': [{
                'glass': False,
                'image-name': 'logo.svg',
                'name': 'logo',
            }],
            # The logo has no shadow (the designer's icon.svg).
            'shadow': {'kind': 'none', 'opacity': 0.5},
            'translucency': {'enabled': True, 'value': 0.4},
        }],
        'supported-platforms': {'squares': 'shared'},
    }
    (path / 'icon.json').write_text(json.dumps(document, indent=2) + '\n')


def main():
    src = Path(sys.argv[1]).resolve()
    print('[bro] Rebranding : BRANDING')
    rebrand_branding_file(src)
    print('[bro] Rebranding : textes')
    rebrand_strings(src)
    print('[bro] Rebranding : icônes')
    rebrand_icons(src)


if __name__ == '__main__':
    main()
