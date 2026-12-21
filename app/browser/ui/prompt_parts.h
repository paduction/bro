#ifndef BRO_BROWSER_UI_PROMPT_PARTS_H_
#define BRO_BROWSER_UI_PROMPT_PARTS_H_

#include <string>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view.h"

namespace bro {

// Parts of the prototype's prompts (docs/design/etape-2: the update window,
// the default browser card): Bro's blue, the 36 px glyph tile, the buttons.
inline constexpr SkColor kBroBlue = SkColorSetRGB(0x00, 0x57, 0xFF);
inline constexpr SkColor kBroBlueHover = SkColorSetRGB(0x00, 0x47, 0xD6);

// Bro's glyph (app/branding/glyph.svg, without shadow) fitted in `bounds`.
void PaintBroGlyph(gfx::Canvas* canvas, const gfx::RectF& bounds);

// A 36 px square, radius 10: Bro's glyph on a light blue to pink gradient.
class PromptGlyph : public views::View {
  METADATA_HEADER(PromptGlyph, views::View)

 public:
  PromptGlyph();
  void OnPaint(gfx::Canvas* canvas) override;
};

// 30 px high, radius 8, 12.5 px text: filled blue ("Définir par défaut"),
// or secondary text with a hover background ("Plus tard").
class PromptButton : public views::Button {
  METADATA_HEADER(PromptButton, views::Button)

 public:
  PromptButton(std::u16string text, bool primary, PressedCallback callback);
  void PaintButtonContents(gfx::Canvas* canvas) override;

 private:
  gfx::FontList Font() const;

  std::u16string text_;
  bool primary_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_PROMPT_PARTS_H_
