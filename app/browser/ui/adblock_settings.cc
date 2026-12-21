#include "bro/browser/ui/adblock_settings.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/i18n/number_formatting.h"
#include "base/i18n/time_formatting.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/adblock/list_manager.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_strings.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "ui/base/ime/text_input_flags.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/render_text.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/textarea/textarea.h"
#include "ui/views/layout/fill_layout.h"

namespace bro {

namespace {

using adblock::ListManager;

constexpr int kFieldHeight = 120;
constexpr float kFieldRadius = 6;
// Under the field: that many lines in full, the others counted.
constexpr size_t kMaxLinesShown = 5;
constexpr size_t kMaxLineLength = 60;

// Views' multi-line field keeps the wheel to itself, even with nothing to
// scroll, and leaves the trackpad to the page around it: here both scroll
// the text when it is taller than the field, and the page otherwise.
class FiltersArea : public views::Textarea {
  METADATA_HEADER(FiltersArea, views::Textarea)

 public:
  bool OnMouseWheel(const ui::MouseWheelEvent& event) override {
    return Overflows() && views::Textarea::OnMouseWheel(event);
  }

  void OnScrollEvent(ui::ScrollEvent* event) override {
    if (event->type() == ui::EventType::kScroll &&
        OnMouseWheel(ui::MouseWheelEvent(*event))) {
      event->SetHandled();
    }
  }

 private:
  bool Overflows() {
    return GetRenderText()->GetStringSize().height() >
           GetRenderText()->display_rect().height();
  }
};

BEGIN_METADATA(FiltersArea)
END_METADATA

}  // namespace

void StartAdblockLists(Profile* profile) {
  if (profile->IsOffTheRecord() || !g_browser_process) {
    return;
  }
  ListManager& lists = ListManager::Get();
  lists.SetUserFilters(
      profile->GetPrefs()->GetString(spaces::kAdblockUserFiltersPref));
  lists.StartUpdates(g_browser_process->shared_url_loader_factory());
}

std::u16string AdblockListsText(bool asked) {
  const ListManager::Status status = ListManager::Get().GetStatus();
  if (status.checking) {
    return Tr(u"Recherche de nouvelles listes…");
  }
  std::u16string date;
  if (!status.lists_time.is_null()) {
    date = Tr(u"Listes du $1.", {base::TimeFormatShortDate(status.lists_time)});
  }
  if (asked && status.last_check == ListManager::Check::kFailed) {
    return base::StrCat(
        {Tr(u"La mise à jour n’a pas marché. Réessayez plus tard."), u" ",
         date});
  }
  if (asked && status.last_check == ListManager::Check::kUpToDate) {
    return base::StrCat({Tr(u"Rien de plus récent."), u" ", date});
  }
  return date;
}

void SaveUserFilters(PrefService* prefs, std::u16string_view text) {
  // One kind of line end, so that line numbers are those of the field.
  std::string filters = base::UTF16ToUTF8(text);
  base::ReplaceSubstringsAfterOffset(&filters, 0, "\r\n", "\n");
  std::ranges::replace(filters, '\r', '\n');
  prefs->SetString(spaces::kAdblockUserFiltersPref, filters);
  ListManager::Get().SetUserFilters(filters);
}

std::u16string UserFiltersText(PrefService* prefs) {
  const std::string& filters =
      prefs->GetString(spaces::kAdblockUserFiltersPref);
  if (base::TrimWhitespaceASCII(filters, base::TRIM_ALL).empty()) {
    return std::u16string();
  }
  const ListManager::Status status = ListManager::Get().GetStatus();
  if (status.compiling) {
    return Tr(u"Bro lit vos filtres…");
  }
  if (status.compile_failed) {
    return Tr(u"Bro n’a pas pu lire vos filtres. Les précédents restent "
              u"utilisés.");
  }
  std::u16string text =
      status.understood == 1
          ? Tr(u"1 filtre utilisé, sur les pages ouvertes ensuite.")
          : Tr(u"$1 filtres utilisés, sur les pages ouvertes ensuite.",
               {base::FormatNumber(status.understood)});
  const std::vector<uint32_t>& rejected = status.rejected_lines;
  if (rejected.empty()) {
    return text;
  }
  base::StrAppend(&text, {u"\n", Tr(u"Lignes que Bro ne comprend pas :")});
  const std::vector<std::string_view> lines = base::SplitStringPiece(
      filters, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
  for (size_t i = 0; i < std::min(rejected.size(), kMaxLinesShown); ++i) {
    const size_t number = rejected[i];
    if (number == 0 || number > lines.size()) {
      continue;
    }
    std::u16string line = base::UTF8ToUTF16(lines[number - 1]);
    if (line.size() > kMaxLineLength) {
      line = base::StrCat({line.substr(0, kMaxLineLength), u"…"});
    }
    base::StrAppend(&text, {u"\n", Tr(u"Ligne $1 : $2",
                                      {base::NumberToString16(number), line})});
  }
  if (rejected.size() > kMaxLinesShown) {
    base::StrAppend(
        &text, {u"\n", Tr(u"Et $1 de plus.", {base::NumberToString16(
                                                 rejected.size() -
                                                 kMaxLinesShown)})});
  }
  return text;
}

UserFiltersField::UserFiltersField(PrefService* prefs,
                                   const gfx::FontList& font,
                                   base::RepeatingCallback<Colors()> colors,
                                   base::RepeatingClosure edited)
    : colors_(std::move(colors)), edited_(std::move(edited)) {
  SetLayoutManager(std::make_unique<views::FillLayout>());
  SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
  area_ = AddChildView(std::make_unique<FiltersArea>());
  area_->SetBorder(nullptr);
  area_->SetBackgroundEnabled(false);
  area_->SetFontList(font);
  area_->SetTextInputFlags(ui::TEXT_INPUT_FLAG_AUTOCORRECT_OFF |
                           ui::TEXT_INPUT_FLAG_SPELLCHECK_OFF);
  area_->SetPlaceholderText(
      Tr(u"||pub.exemple.com^\nexemple.com##.banniere"));
  area_->GetViewAccessibility().SetName(Tr(u"Mes filtres"));
  area_->SetText(base::UTF8ToUTF16(
      prefs->GetString(spaces::kAdblockUserFiltersPref)));
  area_->set_controller(this);
}

UserFiltersField::~UserFiltersField() {
  area_->set_controller(nullptr);
}

std::u16string UserFiltersField::GetText() const {
  return std::u16string(area_->GetText());
}

gfx::Size UserFiltersField::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(120, kFieldHeight);
}

void UserFiltersField::OnPaint(gfx::Canvas* canvas) {
  const Colors colors = colors_.Run();
  gfx::RectF bounds(GetLocalBounds());
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(colors.field);
  canvas->DrawRoundRect(bounds, kFieldRadius, flags);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1);
  flags.setColor(colors.ring);
  bounds.Inset(0.5f);
  canvas->DrawRoundRect(bounds, kFieldRadius - 0.5f, flags);
}

void UserFiltersField::ContentsChanged(views::Textfield* sender,
                                       const std::u16string& new_contents) {
  edited_.Run();
}

BEGIN_METADATA(UserFiltersField)
END_METADATA

}  // namespace bro
