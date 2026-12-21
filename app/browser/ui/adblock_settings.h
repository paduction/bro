#ifndef BRO_BROWSER_UI_ADBLOCK_SETTINGS_H_
#define BRO_BROWSER_UI_ADBLOCK_SETTINGS_H_

#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/gfx/font_list.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

class PrefService;
class Profile;

namespace views {
class Textarea;
}

// The ad blocker's part of Bro's settings (Général › Anti-pub): the lists'
// date, and the user's own filters.
namespace bro {

// The profile's filters in use, and the lists kept up to date from now on
// (bro/browser/adblock/list_manager.h). Called when a window opens; nothing
// for a private one.
void StartAdblockLists(Profile* profile);

// "Listes du 18 déc. 2026." `asked`: the user just looked for new ones, and
// is told if that failed (a check on its own fails silently).
std::u16string AdblockListsText(bool asked);

// Saves the user's filters in the profile and puts them in use.
void SaveUserFilters(PrefService* prefs, std::u16string_view text);
// How many are applied and the lines Bro did not understand, or empty.
std::u16string UserFiltersText(PrefService* prefs);

// The field for them, one per line, drawn as the settings' other fields.
class UserFiltersField : public views::View, public views::TextfieldController {
  METADATA_HEADER(UserFiltersField, views::View)

 public:
  struct Colors {
    SkColor field;
    SkColor ring;
  };

  // `colors` follow the theme; `edited` runs at each change.
  UserFiltersField(PrefService* prefs,
                   const gfx::FontList& font,
                   base::RepeatingCallback<Colors()> colors,
                   base::RepeatingClosure edited);
  ~UserFiltersField() override;

  std::u16string GetText() const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaint(gfx::Canvas* canvas) override;

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;

 private:
  const base::RepeatingCallback<Colors()> colors_;
  const base::RepeatingClosure edited_;
  raw_ptr<views::Textarea> area_ = nullptr;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_ADBLOCK_SETTINGS_H_
