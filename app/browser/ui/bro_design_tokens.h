#ifndef BRO_BROWSER_UI_BRO_DESIGN_TOKENS_H_
#define BRO_BROWSER_UI_BRO_DESIGN_TOKENS_H_

#include "third_party/skia/include/core/SkColor.h"

// Bro design system v0.1 (docs/design/etape-1/Bro - Design system.dc.html),
// with its OKLCH tokens converted to sRGB.
namespace bro::tokens {

// Radii: nested elements always use a smaller radius than their container.
inline constexpr int kRadiusFavicon = 4;
inline constexpr int kRadiusRow = 7;
inline constexpr int kRadiusAddressField = 8;
inline constexpr int kRadiusTile = 10;
inline constexpr int kRadiusPopover = 12;

// Gap between the web zone and the window edges (the sidebar material shows
// through it).
inline constexpr int kWebZoneMargin = 8;
// The web zone's shadow (ui::Shadow elevation), soft enough for that gap.
inline constexpr int kPageShadowElevation = 4;
// Gap between the floating sidebar and the window edges.
inline constexpr int kFloatingSidebarMargin = 6;

// The window's corner radius: 16 since macOS 26, 10 before.
int WindowCornerRadius();
// Shapes set into the window's corners are concentric with them, as Apple
// asks: their radius is the window's less the gap, so that the gap keeps its
// width around the curve.
int WebZoneRadius();
int FloatingSidebarRadius();

// Neutrals. Translucent ones sit on the OS material.
inline constexpr SkColor kTextLight = SkColorSetRGB(0x19, 0x1B, 0x1D);
inline constexpr SkColor kTextSecondaryLight = SkColorSetRGB(0x50, 0x53, 0x57);
inline constexpr SkColor kTextTertiaryLight = SkColorSetRGB(0x69, 0x6C, 0x71);
inline constexpr SkColor kTextDark = SkColorSetRGB(0xED, 0xEE, 0xF0);
inline constexpr SkColor kTextSecondaryDark = SkColorSetRGB(0xAF, 0xB1, 0xB5);
inline constexpr SkColor kTextTertiaryDark = SkColorSetRGB(0x8E, 0x90, 0x95);
// "Séparateur" (hairline): oklch(0.25 0.01 260 / .10), white / .09 on dark.
inline constexpr SkColor kHairLight = SkColorSetARGB(0x1A, 0x1F, 0x22, 0x27);
inline constexpr SkColor kHairDark = SkColorSetARGB(0x17, 0xFF, 0xFF, 0xFF);
// "Survol" (hover): oklch(0.25 0.01 260 / .055) on light, white / .06 on dark.
inline constexpr SkColor kHoverLight = SkColorSetARGB(0x0E, 0x1F, 0x22, 0x27);
inline constexpr SkColor kHoverDark = SkColorSetARGB(0x0F, 0xFF, 0xFF, 0xFF);
// A step above hover, for pressed / hovered fields.
inline constexpr SkColor kHoverStrongLight =
    SkColorSetARGB(0x18, 0x1F, 0x22, 0x27);
inline constexpr SkColor kHoverStrongDark =
    SkColorSetARGB(0x1A, 0xFF, 0xFF, 0xFF);
// "Champ" (field): oklch(0.25 0.01 260 / .06), white / .07 on dark.
inline constexpr SkColor kFieldLight = SkColorSetARGB(0x0F, 0x1F, 0x22, 0x27);
inline constexpr SkColor kFieldDark = SkColorSetARGB(0x12, 0xFF, 0xFF, 0xFF);
inline constexpr SkColor kWebZoneLight = SkColorSetRGB(0xFE, 0xFD, 0xFC);
inline constexpr SkColor kWebZoneDark = SkColorSetRGB(0x13, 0x14, 0x16);

// Space accents: same lightness and chroma (L 0.62, C 0.17), only the hue
// changes, so contrast stays constant from one Space to another.
inline constexpr SkColor kAccentPerso = SkColorSetRGB(0x8F, 0x6C, 0xE0);
inline constexpr SkColor kAccentTravail = SkColorSetRGB(0x12, 0x89, 0xE7);
inline constexpr SkColor kAccentClient = SkColorSetRGB(0x00, 0xA2, 0x56);
// Unread badge: the only color outside the Space accents.
inline constexpr SkColor kBadge = SkColorSetRGB(0xDE, 0x3B, 0x3D);

}  // namespace bro::tokens

#endif  // BRO_BROWSER_UI_BRO_DESIGN_TOKENS_H_
