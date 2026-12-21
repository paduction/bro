#ifndef BRO_BROWSER_UI_COLOR_BRO_COLOR_MIXER_H_
#define BRO_BROWSER_UI_COLOR_BRO_COLOR_MIXER_H_

namespace ui {
class ColorProvider;
struct ColorProviderKey;
}  // namespace ui

namespace bro {

// Overrides Chromium colors with Bro's design tokens. Added after Chromium's
// own mixers (but before custom themes) by AddChromeColorMixers().
void AddBroColorMixer(ui::ColorProvider* provider,
                      const ui::ColorProviderKey& key);

}  // namespace bro

#endif  // BRO_BROWSER_UI_COLOR_BRO_COLOR_MIXER_H_
