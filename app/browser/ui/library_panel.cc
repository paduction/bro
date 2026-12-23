#include "bro/browser/ui/library_panel.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/case_conversion.h"
#include "base/json/values_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "bro/browser/boosts/boost_rules.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/boost_panel.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/downloads_button.h"
#include "bro/browser/ui/file_thumbnail.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_view.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/download/drag_download_item.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/download_manager.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/scrollbar/scroll_bar.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// Rows this far from the card's edges, and what they hold from theirs.
constexpr int kEdge = 8;
constexpr int kInset = 8;
// The sections stay between the window buttons and the library's button (the
// sidebar's bottom bar).
constexpr int kColumnTop = 48;
constexpr int kColumnFoot = 44;
constexpr int kHeadingHeight = 46;
constexpr int kFieldHeight = 32;
constexpr int kRowHeight = 42;
constexpr int kDayHeight = 24;
constexpr int kTileGap = 8;
// The grid's, within the rows'.
constexpr int kGridEdge = 8;
constexpr float kTileRatio = 0.72f;
constexpr int kTileRadius = 9;
// Beyond, the search finds the others.
constexpr size_t kMaxRows = 200;
constexpr size_t kMaxTiles = 80;
constexpr size_t kMaxCaptures = 200;

constexpr char kCapturePath[] = "path";
constexpr char kCaptureTime[] = "time";

// The section shown last, for the next time.
LibraryPanel::Section& LastSection() {
  static LibraryPanel::Section section = LibraryPanel::Section::kDownloads;
  return section;
}

SkColor Fg(bool dark) {
  return dark ? tokens::kTextDark : tokens::kTextLight;
}
SkColor Fg2(bool dark) {
  return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
}
SkColor Fg3(bool dark) {
  return dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
}
SkColor Hover(bool dark) {
  return dark ? tokens::kHoverDark : tokens::kHoverLight;
}
SkColor Field(bool dark) {
  return dark ? tokens::kFieldDark : tokens::kFieldLight;
}

// The card, and the section shown in the column: one surface.
SkColor Ground(bool dark) {
  return SkColorSetA(SK_ColorWHITE, dark ? 0x14 : 0x99);
}

gfx::FontList Small() {
  return gfx::FontList().DeriveWithSizeDelta(-2);
}

struct SectionInfo {
  LibraryPanel::Section section;
  Icon icon;
  // In the column, then in full over what it holds.
  const char16_t* label;
  const char16_t* name;
  // In its search field.
  const char16_t* search;
};
constexpr auto kSections = std::to_array<SectionInfo>(
    {{LibraryPanel::Section::kDownloads, Icon::kDownload, u"Fichiers",
      u"Téléchargements", u"Rechercher un fichier"},
     {LibraryPanel::Section::kMedia, Icon::kImage, u"Médias",
      u"Images et vidéos", u"Rechercher une image ou une vidéo"},
     {LibraryPanel::Section::kArchive, Icon::kArchive, u"Archives",
      u"Onglets archivés", u"Rechercher dans les archives"},
     {LibraryPanel::Section::kBoosts, Icon::kBrush, u"Boosts", u"Boosts",
      u"Rechercher un Boost"},
     {LibraryPanel::Section::kSpaces, Icon::kTarget, u"Spaces", u"Spaces",
      u"Rechercher un Space"}});

const SectionInfo& InfoOf(LibraryPanel::Section section) {
  return *std::ranges::find(kSections, section, &SectionInfo::section);
}

bool IsMedia(const download::DownloadItem& item) {
  const std::string mime = item.GetMimeType();
  if (mime.starts_with("image/") || mime.starts_with("video/")) {
    return true;
  }
  static constexpr auto kExtensions = std::to_array<std::string_view>(
      {".png", ".jpg", ".jpeg", ".gif", ".webp", ".heic", ".avif", ".svg",
       ".tif", ".tiff", ".bmp", ".mp4", ".mov", ".m4v", ".webm", ".mkv"});
  return std::ranges::contains(
      kExtensions,
      base::ToLowerASCII(item.GetTargetFilePath().FinalExtension()));
}

bool IsVideo(const base::FilePath& path) {
  static constexpr auto kExtensions = std::to_array<std::string_view>(
      {".mp4", ".mov", ".m4v", ".webm", ".mkv", ".avi"});
  return std::ranges::contains(kExtensions,
                               base::ToLowerASCII(path.FinalExtension()));
}

// "3 sites épinglés · 5 onglets ouverts", what there is of them.
std::u16string SpaceDetail(size_t pinned, size_t open) {
  std::vector<std::u16string> parts;
  if (pinned > 0) {
    parts.push_back(pinned == 1 ? Tr(u"1 site épinglé")
                                : Tr(u"$1 sites épinglés",
                                     {base::NumberToString16(pinned)}));
  }
  if (open > 0) {
    parts.push_back(
        open == 1 ? Tr(u"1 onglet ouvert")
                  : Tr(u"$1 onglets ouverts", {base::NumberToString16(open)}));
  }
  return parts.empty() ? Tr(u"Vide") : base::JoinString(parts, u" · ");
}

size_t CountSites(const spaces::PinnedTree& tree) {
  size_t count = 0;
  for (const spaces::PinnedEntry& entry : tree) {
    count += entry.url.empty() ? CountSites(entry.children) : 1;
  }
  return count;
}

// One section's button in the column: its icon, its name under it.
class SectionTab : public views::Button {
  METADATA_HEADER(SectionTab, views::Button)

 public:
  static constexpr int kTabWidth = 76;
  static constexpr int kTabHeight = 66;

  SectionTab(const SectionInfo& info, PressedCallback callback)
      : views::Button(std::move(callback)),
        section_(info.section),
        icon_(info.icon),
        label_(Tr(info.label)) {
    motion::FadeHover(this);
    const std::u16string name = Tr(info.name);
    if (name != label_) {
      SetTooltipText(name);
    }
    GetViewAccessibility().SetName(name);
    GetViewAccessibility().SetRole(ax::mojom::Role::kTab);
    SetInstallFocusRingOnFocus(false);
  }

  LibraryPanel::Section section() const { return section_; }
  void Set(bool selected, SkColor accent) {
    selected_ = selected;
    accent_ = accent;
    GetViewAccessibility().SetIsSelected(selected);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const double lit = selected_ || GetState() == STATE_PRESSED
                           ? 1
                           : hover_animation().GetCurrentValue();
    if (lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(motion::Part(selected_ ? Ground(dark) : Hover(dark), lit));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusTile,
                            flags);
    }
    constexpr int kIcon = 24;
    constexpr int kGap = 5;
    const gfx::FontList font = gfx::FontList().Derive(
        -1, gfx::Font::NORMAL,
        selected_ ? gfx::Font::Weight::MEDIUM : gfx::Font::Weight::NORMAL);
    const int top = (height() - kIcon - kGap - font.GetHeight()) / 2;
    PaintIcon(canvas, icon_,
              gfx::RectF((width() - kIcon) / 2.0f, top, kIcon, kIcon),
              !selected_ ? Fg2(dark)
              : dark     ? Fg(dark)
                         : accent_);
    canvas->DrawStringRectWithFlags(
        label_, font, selected_ ? Fg(dark) : Fg2(dark),
        gfx::Rect(0, top + kIcon + kGap, width(), font.GetHeight()),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const LibraryPanel::Section section_;
  const Icon icon_;
  const std::u16string label_;
  bool selected_ = false;
  SkColor accent_ = SK_ColorGRAY;
};

BEGIN_METADATA(SectionTab)
END_METADATA

// What one types in the search: its frame shows where the focus is.
class SearchText : public views::Textfield {
  METADATA_HEADER(SearchText, views::Textfield)

 public:
  SearchText() {
    SetBorder(nullptr);
    SetBackgroundEnabled(false);
    views::FocusRing::Remove(this);
  }
  void OnFocus() override {
    views::Textfield::OnFocus();
    parent()->SchedulePaint();
  }
  void OnBlur() override {
    views::Textfield::OnBlur();
    parent()->SchedulePaint();
  }
};

BEGIN_METADATA(SearchText)
END_METADATA

// The search at the top of each section: a lens, the text, then × to erase it.
class SearchField : public views::View {
  METADATA_HEADER(SearchField, views::View)

 public:
  SearchField(views::TextfieldController* controller,
              base::RepeatingClosure clear) {
    field_ = AddChildView(std::make_unique<SearchText>());
    field_->set_controller(controller);
    clear_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kX, Tr(u"Effacer la recherche"), std::move(clear)));
    clear_->SetVisible(false);
  }

  views::Textfield* field() { return field_; }
  void Set(const std::u16string& placeholder, SkColor accent) {
    if (placeholder != placeholder_) {
      placeholder_ = placeholder;
      field_->GetViewAccessibility().SetName(placeholder);
    }
    accent_ = accent;
    clear_->SetVisible(!field_->GetText().empty());
    SchedulePaint();
  }

  void Layout(PassKey) override {
    constexpr int kButton = CardIconButton::kSize;
    const int right = width() - 3 - kButton;
    clear_->SetBounds(right, (height() - kButton) / 2, kButton, kButton);
    const int text_height = field_->GetPreferredSize().height();
    field_->SetBounds(kText, (height() - text_height) / 2,
                      std::max(0, right - 2 - kText), text_height);
  }
  // Beside the text too, a click is for it.
  bool OnMousePressed(const ui::MouseEvent& event) override {
    field_->RequestFocus();
    return true;
  }
  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    return ui::mojom::CursorType::kIBeam;
  }
  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(Field(dark));
    canvas->DrawRoundRect(bounds, kRadius, flags);
    if (field_->HasFocus()) {
      constexpr float kRing = 1.5f;
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(kRing);
      flags.setColor(accent_);
      bounds.Inset(kRing / 2);
      canvas->DrawRoundRect(bounds, kRadius - kRing / 2, flags);
    }
    PaintIcon(canvas, Icon::kSearch,
              gfx::RectF(9, (height() - 15) / 2.0f, 15, 15), Fg2(dark));
    // Not the text field's own: as dark as what one types.
    if (field_->GetText().empty()) {
      canvas->DrawStringRectWithFlags(
          placeholder_, field_->GetFontList(), Fg3(dark),
          gfx::Rect(kText, 0, width() - kText - 8, height()),
          gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }

 private:
  static constexpr float kRadius = 9;
  static constexpr int kText = 30;

  std::u16string placeholder_;
  raw_ptr<SearchText> field_ = nullptr;
  raw_ptr<CardIconButton> clear_ = nullptr;
  SkColor accent_ = SK_ColorGRAY;
};

BEGIN_METADATA(SearchField)
END_METADATA

// "Hier": the title of a day.
class DayLabel : public views::View {
  METADATA_HEADER(DayLabel, views::View)

 public:
  explicit DayLabel(std::u16string text) : text_(std::move(text)) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kHeading);
    GetViewAccessibility().SetName(text_);
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(0), kDayHeight);
  }
  void OnPaint(gfx::Canvas* canvas) override {
    canvas->DrawStringRectWithFlags(
        text_, Small().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
        Fg3(IsDarkTheme(this)), gfx::Rect(kInset, 4, width() - kInset * 2, 18),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const std::u16string text_;
};

BEGIN_METADATA(DayLabel)
END_METADATA

// An archived tab, a Boost, a Space: a picture, a name and a line under it,
// and what can be done at the right.
class LibraryRow : public views::Button {
  METADATA_HEADER(LibraryRow, views::Button)

 public:
  struct Look {
    std::u16string title;
    std::u16string detail;
    // The picture: an icon, an emoji or a pastille; else the site's, its
    // letter until it comes.
    std::optional<Icon> icon;
    std::u16string emoji;
    bool pastille = false;
    SkColor color = SK_ColorGRAY;
    // The Space it was in.
    std::optional<SkColor> dot;
    bool selected = false;
  };

  LibraryRow(Look look, PressedCallback callback)
      : views::Button(std::move(callback)), look_(std::move(look)) {
    SetNotifyEnterExitOnChild(true);
    SetInstallFocusRingOnFocus(false);
    GetViewAccessibility().SetName(look_.title + u", " + look_.detail);
    SetTooltipText(look_.title);
  }

  void SetImage(const ui::ImageModel& image) {
    image_ = image;
    SchedulePaint();
  }
  // At the right: always there, or under the pointer only.
  template <typename T>
  T* SetAction(std::unique_ptr<T> action, bool on_hover) {
    T* view = AddChildView(std::move(action));
    action_ = view;
    on_hover_ = on_hover;
    view->SetVisible(!on_hover);
    return view;
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(0), kRowHeight);
  }

  void Layout(PassKey) override {
    right_ = width() - kInset;
    if (action_ && action_->GetVisible()) {
      const gfx::Size size = action_->GetPreferredSize();
      right_ -= size.width();
      action_->SetBounds(right_, (height() - size.height()) / 2, size.width(),
                         size.height());
      right_ -= 6;
    }
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    UpdateAction(true);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    UpdateAction(false);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const bool hovered = GetState() == STATE_HOVERED ||
                         GetState() == STATE_PRESSED || IsMouseHovered();
    if (hovered || look_.selected) {
      flags.setColor(look_.selected
                         ? SkColorSetA(look_.color, dark ? 0x33 : 0x24)
                         : Hover(dark));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusRow,
                            flags);
    }
    PaintPicture(canvas, dark);
    constexpr int kTextX = kInset + 16 + 10;
    const int text_w = std::max(0, right_ - kTextX);
    const gfx::FontList font;
    const gfx::FontList small = Small();
    const int top = (height() - font.GetHeight() - 1 - small.GetHeight()) / 2;
    constexpr int kText =
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING;
    canvas->DrawStringRectWithFlags(
        look_.title, font, Fg(dark),
        gfx::Rect(kTextX, top, text_w, font.GetHeight()), kText);
    int detail_x = kTextX;
    const int detail_y = top + font.GetHeight() + 1;
    if (look_.dot) {
      flags.setColor(*look_.dot);
      canvas->DrawCircle(
          gfx::PointF(detail_x + 3, detail_y + small.GetHeight() / 2.0f), 3,
          flags);
      detail_x += 11;
    }
    canvas->DrawStringRectWithFlags(
        look_.detail, small, Fg3(dark),
        gfx::Rect(detail_x, detail_y, std::max(0, right_ - detail_x),
                  small.GetHeight()),
        kText);
  }

 private:
  void UpdateAction(bool hovered) {
    if (action_ && on_hover_ && action_->GetVisible() != hovered) {
      action_->SetVisible(hovered);
      InvalidateLayout();
      SchedulePaint();
    }
  }

  void PaintPicture(gfx::Canvas* canvas, bool dark) {
    const gfx::RectF box(kInset, (height() - 16) / 2.0f, 16, 16);
    const gfx::PointF center = box.CenterPoint();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (!look_.emoji.empty()) {
      PaintEmoji(canvas, look_.emoji, gfx::FontList().DeriveWithSizeDelta(1),
                 center);
    } else if (look_.icon) {
      PaintIcon(canvas, *look_.icon, box, look_.color);
    } else if (look_.pastille) {
      flags.setColor(look_.color);
      canvas->DrawCircle(center, 5, flags);
    } else if (!image_.IsEmpty() && GetColorProvider()) {
      const gfx::ImageSkia image = image_.Rasterize(GetColorProvider());
      flags.setFilterQuality(cc::PaintFlags::FilterQuality::kMedium);
      canvas->DrawImageInt(image, 0, 0, image.width(), image.height(), kInset,
                           (height() - 16) / 2, 16, 16,
                           /*filter=*/true, flags);
    } else {
      flags.setColor(Field(dark));
      canvas->DrawRoundRect(box, tokens::kRadiusFavicon, flags);
      canvas->DrawStringRectWithFlags(
          base::i18n::ToUpper(look_.title.substr(0, 1)),
          Small().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD), Fg2(dark),
          gfx::ToEnclosingRect(box),
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }

  const Look look_;
  ui::ImageModel image_;
  raw_ptr<views::View> action_ = nullptr;
  bool on_hover_ = false;
  int right_ = 0;
};

BEGIN_METADATA(LibraryRow)
END_METADATA

// An image or a video: its picture, filling a rounded tile. A click opens
// it, ⌘-click shows it in the Finder, and a download is dragged as its file.
class MediaTile : public views::Button, public views::ContextMenuController {
  METADATA_HEADER(MediaTile, views::Button)

 public:
  MediaTile(Profile* profile,
            DownloadsButton* downloads,
            const base::FilePath& path,
            std::optional<uint32_t> download,
            SkColor accent)
      : views::Button(
            base::BindRepeating(&MediaTile::Pressed, base::Unretained(this))),
        profile_(profile->GetWeakPtr()),
        downloads_(downloads),
        path_(path),
        download_(download),
        accent_(accent) {
    SetInstallFocusRingOnFocus(false);
    set_context_menu_controller(this);
    name_ = path_.BaseName().LossyDisplayName();
    GetViewAccessibility().SetName(name_);
    SetTooltipText(name_ + u"\n" +
                   Tr(u"Ouvrir · ⌘-clic : afficher dans le Finder"));
  }

  const base::FilePath& path() const { return path_; }
  void SetPicture(const gfx::ImageSkia& picture) {
    picture_ = picture;
    SchedulePaint();
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_point_ = event.location();
    return views::Button::OnMousePressed(event);
  }
  bool OnMouseDragged(const ui::MouseEvent& event) override {
    download::DownloadItem* item =
        download_ ? downloads_->Find(*download_) : nullptr;
    if (!item || !event.IsOnlyLeftMouseButton() ||
        !ExceededDragThreshold(event.location() - press_point_)) {
      return views::Button::OnMouseDragged(event);
    }
    SetState(STATE_NORMAL);
    DragDownloadItem(item, nullptr, GetWidget()->GetNativeView());
    return true;
  }

  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override {
    BroMenu::ShowAt(
        this, point,
        base::BindRepeating(
            [](base::WeakPtr<Profile> profile, base::FilePath path) {
              BroMenu::Page page;
              page.items.push_back(
                  {.text = Tr(u"Ouvrir"),
                   .icon = Icon::kEye,
                   .run = base::BindRepeating(&MediaTile::Open, profile, path,
                                              /*reveal=*/false)});
              page.items.push_back(
                  {.text = Tr(u"Afficher dans le Finder"),
                   .icon = Icon::kSearch,
                   .run = base::BindRepeating(&MediaTile::Open, profile, path,
                                              /*reveal=*/true)});
              return page;
            },
            profile_, path_),
        accent_);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    {
      gfx::ScopedCanvas scoped(canvas);
      const SkRRect shape = SkRRect::MakeRectXY(gfx::RectFToSkRect(bounds),
                                                kTileRadius, kTileRadius);
      canvas->ClipPath(SkPath::RRect(shape), /*do_anti_alias=*/true);
      flags.setColor(Field(dark));
      canvas->DrawRect(bounds, flags);
      if (picture_.isNull()) {
        PaintFileGlyph(canvas,
                       gfx::RectF(bounds.CenterPoint().x() - 12,
                                  bounds.CenterPoint().y() - 15, 24, 30),
                       SkColorSetRGB(0x3E, 0x63, 0xDD), dark);
      } else {
        // Fills the tile, its middle kept.
        const float scale = std::max(bounds.width() / picture_.width(),
                                     bounds.height() / picture_.height());
        const int w = static_cast<int>(bounds.width() / scale);
        const int h = static_cast<int>(bounds.height() / scale);
        flags.setColor(SK_ColorBLACK);  // Opaque.
        flags.setFilterQuality(cc::PaintFlags::FilterQuality::kMedium);
        canvas->DrawImageInt(picture_, (picture_.width() - w) / 2,
                             (picture_.height() - h) / 2, w, h, 0, 0, width(),
                             height(), /*filter=*/true, flags);
      }
      if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
        flags.setColor(SkColorSetA(dark ? SK_ColorWHITE : SK_ColorBLACK, 0x1F));
        canvas->DrawRect(bounds, flags);
      }
    }
    if (IsVideo(path_)) {
      flags.setColor(SkColorSetA(SK_ColorBLACK, 0x8C));
      canvas->DrawCircle(bounds.CenterPoint(), 13, flags);
      PaintIcon(canvas, Icon::kPlay,
                gfx::RectF(bounds.CenterPoint().x() - 6,
                           bounds.CenterPoint().y() - 7, 14, 14),
                SK_ColorWHITE);
    }
    // Its edge, for a picture of the sidebar's color.
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, kTileRadius - 0.5f, flags);
  }

 private:
  static void Open(base::WeakPtr<Profile> profile,
                   const base::FilePath& path,
                   bool reveal) {
    if (!profile) {
      return;
    }
    if (reveal) {
      platform_util::ShowItemInFolder(profile.get(), path);
    } else {
      platform_util::OpenItem(profile.get(), path, platform_util::OPEN_FILE,
                              base::DoNothing());
    }
  }
  void Pressed(const ui::Event& event) {
    Open(profile_, path_, event.IsCommandDown());
  }

  const base::WeakPtr<Profile> profile_;
  const raw_ptr<DownloadsButton> downloads_;
  const base::FilePath path_;
  const std::optional<uint32_t> download_;
  const SkColor accent_;
  std::u16string name_;
  gfx::ImageSkia picture_;
  gfx::Point press_point_;
};

BEGIN_METADATA(MediaTile)
END_METADATA

// The tiles, two by two.
class MediaGrid : public views::View {
  METADATA_HEADER(MediaGrid, views::View)

 public:
  static int TileHeight(int width) {
    return static_cast<int>(TileWidth(width) * kTileRatio);
  }
  static int TileWidth(int width) {
    return (width - 2 * kGridEdge - kTileGap) / 2;
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int width = available_size.width().value_or(0);
    const int rows = (static_cast<int>(children().size()) + 1) / 2;
    return gfx::Size(width, rows * (TileHeight(width) + kTileGap));
  }
  void Layout(PassKey) override {
    const int w = TileWidth(width());
    const int h = TileHeight(width());
    for (size_t i = 0; i < children().size(); ++i) {
      children()[i]->SetBounds(
          kGridEdge + static_cast<int>(i % 2) * (w + kTileGap),
          static_cast<int>(i / 2) * (h + kTileGap), w, h);
    }
  }
};

BEGIN_METADATA(MediaGrid)
END_METADATA

// "Rien ici pour l'instant": a section without anything.
class EmptyNote : public views::Label {
  METADATA_HEADER(EmptyNote, views::Label)

 public:
  explicit EmptyNote(const std::u16string& text) : views::Label(text) {
    SetFontList(gfx::FontList().DeriveWithSizeDelta(-1));
    SetMultiLine(true);
    SetLineHeight(17);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetAutoColorReadabilityEnabled(false);
    SetSubpixelRenderingEnabled(false);
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, kInset)));
  }
  void OnThemeChanged() override {
    views::Label::OnThemeChanged();
    SetEnabledColor(Fg3(IsDarkTheme(this)));
  }
};

BEGIN_METADATA(EmptyNote)
END_METADATA

}  // namespace

void RememberCapture(PrefService* prefs, const base::FilePath& path) {
  ScopedListPrefUpdate update(prefs, spaces::kCapturesPref);
  update->Insert(update->begin(),
                 base::Value(base::DictValue()
                                 .Set(kCapturePath, base::FilePathToValue(path))
                                 .Set(kCaptureTime,
                                      base::TimeToValue(base::Time::Now()))));
  while (update->size() > kMaxCaptures) {
    update->erase(update->end() - 1);
  }
}

// The five sections' buttons, one under the other; less tall in a low window.
class LibraryPanel::Tabs : public views::View {
  METADATA_HEADER(Tabs, views::View)

 public:
  static constexpr int kGap = 18;

  explicit Tabs(base::RepeatingCallback<void(Section)> show) {
    GetViewAccessibility().SetRole(ax::mojom::Role::kTabList);
    GetViewAccessibility().SetName(Tr(u"Bibliothèque"));
    for (const SectionInfo& info : kSections) {
      tabs_.push_back(AddChildView(std::make_unique<SectionTab>(
          info, base::BindRepeating(show, info.section))));
    }
  }
  void Select(Section section, SkColor accent) {
    for (SectionTab* tab : tabs_) {
      tab->Set(tab->section() == section, accent);
    }
  }
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        SectionTab::kTabWidth,
        static_cast<int>(tabs_.size()) * (SectionTab::kTabHeight + kGap) -
            kGap);
  }
  void Layout(PassKey) override {
    const int count = static_cast<int>(tabs_.size());
    const int tab_height = std::clamp((height() - kGap * (count - 1)) / count,
                                      0, SectionTab::kTabHeight);
    int y = 0;
    for (SectionTab* tab : tabs_) {
      tab->SetBounds(0, y, width(), tab_height);
      y += tab_height + kGap;
    }
  }

 private:
  std::vector<raw_ptr<SectionTab>> tabs_;
};

BEGIN_METADATA(LibraryPanel, Tabs)
END_METADATA

// LibraryPanel ----------------------------------------------------------------

LibraryPanel::LibraryPanel(BrowserView* browser_view,
                           SpacesController* controller,
                           DownloadsButton* downloads,
                           base::RepeatingClosure close)
    : browser_view_(browser_view),
      controller_(controller),
      downloads_(downloads),
      close_(std::move(close)),
      section_(LastSection()) {
  SetFocusBehavior(FocusBehavior::ALWAYS);
  GetViewAccessibility().SetRole(ax::mojom::Role::kPane);
  GetViewAccessibility().SetName(Tr(u"Bibliothèque"));

  auto label = [&](const std::u16string& text, gfx::FontList font) {
    auto* view = AddChildView(std::make_unique<views::Label>(text));
    view->SetFontList(font);
    view->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    view->SetAutoColorReadabilityEnabled(false);
    view->SetSubpixelRenderingEnabled(false);
    return view;
  };
  const gfx::FontList semibold =
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
  close_button_ = AddChildView(
      std::make_unique<CardIconButton>(Icon::kX, Tr(u"Fermer"), close_));
  tabs_ = AddChildView(std::make_unique<Tabs>(
      base::BindRepeating(&LibraryPanel::Show, base::Unretained(this))));
  heading_ = label(std::u16string(), semibold.DeriveWithSizeDelta(1));

  search_ = AddChildView(std::make_unique<SearchField>(
      this,
      base::BindRepeating(&LibraryPanel::ClearSearch, base::Unretained(this))));
  field_ = views::AsViewClass<SearchField>(search_)->field();

  scroll_ = AddChildView(std::make_unique<views::ScrollView>());
  scroll_->SetBackgroundColor(std::nullopt);
  scroll_->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  scroll_->SetDrawOverflowIndicator(false);
  scroll_->SetVerticalScrollBar(CreateSidebarScrollBar());
  list_ = scroll_->SetContents(std::make_unique<views::View>());
  list_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::TLBR(0, kEdge, 8, kEdge), 2));

  PrefService* prefs = controller_->profile()->GetPrefs();
  prefs_.Init(prefs);
  const base::RepeatingClosure refresh =
      base::BindRepeating(&LibraryPanel::RefreshLater, base::Unretained(this));
  prefs_.Add(spaces::kArchivePref, refresh);
  prefs_.Add(spaces::kCapturesPref, refresh);
  prefs_.Add(boosts::kBoostsPref, refresh);
  // The files moved or deleted since leave the lists.
  for (Profile* profile : profiles::Loaded(controller_->profile())) {
    if (content::DownloadManager* manager = profile->GetDownloadManager()) {
      manager->CheckForHistoryFilesRemoval();
    }
  }
}

LibraryPanel::~LibraryPanel() {
  field_->set_controller(nullptr);
}

void LibraryPanel::Show(Section section) {
  LastSection() = section;
  if (section_ != section) {
    // In from the side of the section chosen, as the column goes.
    enter_from_ = section > section_ ? 12 : -12;
    section_ = section;
    query_.clear();
    field_->SetText(std::u16string());
    scroll_->ScrollToOffset(gfx::PointF());
  }
  signature_.clear();
  // Not from the event of a button that goes (the heading's).
  RefreshLater();
}

void LibraryPanel::RefreshLater() {
  if (refresh_posted_) {
    return;
  }
  refresh_posted_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&LibraryPanel::Refresh, weak_factory_.GetWeakPtr()));
}

void LibraryPanel::SetCardBottom(int bottom) {
  if (card_bottom_ != bottom) {
    card_bottom_ = bottom;
    InvalidateLayout();
    SchedulePaint();
  }
}

gfx::Rect LibraryPanel::CardBounds() const {
  // In line with the page's card, at its right.
  constexpr int kMargin = tokens::kWebZoneMargin;
  return gfx::Rect(kColumnWidth, kMargin,
                   std::max(0, width() - kColumnWidth - kMargin),
                   std::max(0, card_bottom_ - kMargin));
}

bool LibraryPanel::IsCaptionAt(const gfx::Point& point) const {
  const gfx::Rect card = CardBounds();
  if (!card.Contains(point)) {
    return !tabs_->bounds().Contains(point);
  }
  return point.y() < card.y() + kHeadingHeight &&
         !close_button_->bounds().Contains(point) &&
         !(heading_action_ && heading_action_->bounds().Contains(point));
}

void LibraryPanel::OnPaintBackground(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(Ground(dark));
  canvas->DrawRoundRect(gfx::RectF(CardBounds()), tokens::WebZoneRadius(),
                        flags);
}

void LibraryPanel::Layout(PassKey) {
  constexpr int kButton = CardIconButton::kSize;
  // In the middle of the window's height, when it has the room.
  const gfx::Size tabs = tabs_->GetPreferredSize();
  const int foot = std::max(kColumnTop, height() - kColumnFoot);
  const int tabs_height = std::min(tabs.height(), foot - kColumnTop);
  tabs_->SetBounds(
      (kColumnWidth - tabs.width()) / 2,
      std::clamp((height() - tabs_height) / 2, kColumnTop, foot - tabs_height),
      tabs.width(), tabs_height);

  const gfx::Rect card = CardBounds();
  const int w = card.width();
  int y = card.y();
  const int button_y = y + (kHeadingHeight - kButton) / 2;
  int right = card.right() - 10 - kButton;
  close_button_->SetBounds(right, button_y, kButton, kButton);
  if (heading_action_) {
    right -= 2 + kButton;
    heading_action_->SetBounds(right, button_y, kButton, kButton);
  }
  const int heading_x = card.x() + kEdge + kInset;
  heading_->SetBounds(heading_x, y, std::max(0, right - 4 - heading_x),
                      kHeadingHeight);
  y += kHeadingHeight;
  search_->SetBounds(heading_x, y, std::max(0, w - 2 * (kEdge + kInset)),
                     kFieldHeight);
  y += kFieldHeight + 10;
  scroll_->SetBounds(card.x(), y, w, std::max(0, card.bottom() - y));
  list_->SetSize(
      gfx::Size(w, list_->GetPreferredSize(views::SizeBounds(w, {})).height()));
}

void LibraryPanel::OnThemeChanged() {
  views::View::OnThemeChanged();
  const bool dark = IsDarkTheme(this);
  heading_->SetEnabledColor(Fg(dark));
  signature_.clear();
  Refresh();
}

bool LibraryPanel::OnKeyPressed(const ui::KeyEvent& event) {
  if (event.key_code() == ui::VKEY_ESCAPE) {
    close_.Run();
    return true;
  }
  return false;
}

void LibraryPanel::ContentsChanged(views::Textfield* sender,
                                   const std::u16string& contents) {
  query_ = base::i18n::FoldCase(base::TrimWhitespace(contents, base::TRIM_ALL));
  RefreshLater();
}

bool LibraryPanel::HandleKeyEvent(views::Textfield* sender,
                                  const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed ||
      event.key_code() != ui::VKEY_ESCAPE) {
    return false;
  }
  if (field_->GetText().empty()) {
    close_.Run();
  } else {
    ClearSearch();
  }
  return true;
}

void LibraryPanel::ClearSearch() {
  field_->SetText(std::u16string());
  field_->RequestFocus();
  ContentsChanged(field_, std::u16string());
}

bool LibraryPanel::Matches(const std::u16string& text) const {
  return query_.empty() ||
         base::i18n::FoldCase(text).find(query_) != std::u16string::npos;
}

void LibraryPanel::Refresh() {
  refresh_posted_ = false;
  if (!GetColorProvider()) {
    return;  // Not in a widget yet: OnThemeChanged() comes.
  }
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  tabs_->Select(section_, accent);
  views::AsViewClass<SearchField>(search_)->Set(Tr(InfoOf(section_).search),
                                                accent);
  switch (section_) {
    case Section::kDownloads:
      BuildDownloads();
      break;
    case Section::kMedia:
      BuildMedia();
      break;
    case Section::kArchive:
      BuildArchive();
      break;
    case Section::kBoosts:
      BuildBoosts();
      break;
    case Section::kSpaces:
      BuildSpaces();
      break;
  }
  if (const int from = std::exchange(enter_from_, 0)) {
    GetWidget()->LayoutRootViewIfNecessary();
    motion::EnterTogether({heading_, scroll_}, gfx::Vector2d(0, from));
  }
}

bool LibraryPanel::Start(const std::string& contents) {
  const std::string signature =
      base::StrCat({base::NumberToString(static_cast<int>(section_)), "\n",
                    base::UTF16ToUTF8(query_), "\n", contents});
  if (signature == signature_) {
    return false;
  }
  signature_ = signature;
  list_->RemoveAllChildViews();
  heading_->SetText(Tr(InfoOf(section_).name));
  if (heading_action_) {
    RemoveChildViewT(heading_action_.ExtractAsDangling());
  }
  InvalidateLayout();
  SchedulePaint();
  return true;
}

void LibraryPanel::SetHeadingAction(Icon icon,
                                    const std::u16string& name,
                                    base::RepeatingClosure run) {
  heading_action_ = AddChildView(
      std::make_unique<CardIconButton>(icon, name, std::move(run)));
}

void LibraryPanel::AddDay(const std::u16string& day, std::u16string* last) {
  if (day != *last) {
    *last = day;
    list_->AddChildView(std::make_unique<DayLabel>(day));
  }
}

void LibraryPanel::AddEmpty(const std::u16string& text) {
  list_->AddChildView(std::make_unique<EmptyNote>(
      query_.empty() ? text : Tr(u"Aucun résultat")));
}

void LibraryPanel::BuildDownloads() {
  std::vector<download::DownloadItem*> items = downloads_->All();
  std::erase_if(items, [this](download::DownloadItem* item) {
    return !Matches(item->GetFileNameToReportUser().LossyDisplayName() + u" " +
                    base::UTF8ToUTF16(item->GetURL().host()));
  });
  items.resize(std::min(items.size(), kMaxRows));
  std::string contents;
  for (const download::DownloadItem* item : items) {
    contents += base::StrCat({base::NumberToString(item->GetId()), ":",
                              base::NumberToString(item->GetState()), " "});
  }
  if (!Start(contents)) {
    for (views::View* row : list_->children()) {
      downloads_->UpdateRow(row);
    }
    return;
  }
  SetHeadingAction(Icon::kFolder, Tr(u"Ouvrir le dossier Téléchargements"),
                   base::BindRepeating(&DownloadsButton::OpenFolder,
                                       base::Unretained(downloads_.get())));
  std::u16string day;
  for (download::DownloadItem* item : items) {
    AddDay(item->GetState() == download::DownloadItem::COMPLETE
               ? DaySection(item->GetEndTime())
               : Tr(u"En cours"),
           &day);
    list_->AddChildView(downloads_->MakeRow(item));
  }
  if (items.empty()) {
    AddEmpty(Tr(u"Vos téléchargements seront rangés ici."));
  }
}

void LibraryPanel::BuildMedia() {
  struct Media {
    base::FilePath path;
    base::Time time;
    std::optional<uint32_t> download;
  };
  std::vector<Media> all;
  for (download::DownloadItem* item : downloads_->All()) {
    if (item->GetState() == download::DownloadItem::COMPLETE &&
        IsMedia(*item) &&
        Matches(item->GetFileNameToReportUser().LossyDisplayName() + u" " +
                base::UTF8ToUTF16(item->GetURL().host()))) {
      all.push_back(
          {item->GetTargetFilePath(), item->GetEndTime(), item->GetId()});
    }
  }
  std::vector<base::FilePath> captures;
  for (const base::Value& value :
       controller_->profile()->GetPrefs()->GetList(spaces::kCapturesPref)) {
    const base::DictValue* dict = value.GetIfDict();
    const std::optional<base::FilePath> path =
        dict ? base::ValueToFilePath(dict->Find(kCapturePath)) : std::nullopt;
    const std::optional<base::Time> time =
        dict ? base::ValueToTime(dict->Find(kCaptureTime)) : std::nullopt;
    if (path && time) {
      captures.push_back(*path);
      if (!missing_.contains(*path) &&
          Matches(path->BaseName().LossyDisplayName())) {
        all.push_back({*path, *time, std::nullopt});
      }
    }
  }
  std::ranges::stable_sort(all, std::greater<>(), &Media::time);
  all.resize(std::min(all.size(), kMaxTiles));
  std::string contents;
  for (const Media& media : all) {
    contents += media.path.value() + "\n";
  }
  if (!Start(contents)) {
    return;
  }
  // Most recent first, without their days: a picture is found by its look.
  auto* grid = all.empty() ? nullptr
                           : list_->AddChildView(std::make_unique<MediaGrid>());
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  for (const Media& media : all) {
    auto* tile = grid->AddChildView(
        std::make_unique<MediaTile>(controller_->profile(), downloads_,
                                    media.path, media.download, accent));
    auto [it, added] = thumbnails_.try_emplace(media.path);
    if (!added) {
      tile->SetPicture(it->second);
      continue;
    }
    FetchFileThumbnail(media.path, gfx::Size(170, 124),
                       base::BindOnce(&LibraryPanel::OnThumbnail,
                                      weak_factory_.GetWeakPtr(), media.path));
  }
  if (all.empty()) {
    AddEmpty(
        Tr(u"Les images et les vidéos téléchargées, et vos captures de "
           u"page, se retrouvent ici."));
  }
  // The captures deleted since.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](std::vector<base::FilePath> paths) {
            std::set<base::FilePath> missing;
            for (const base::FilePath& path : paths) {
              if (!base::PathExists(path)) {
                missing.insert(path);
              }
            }
            return missing;
          },
          std::move(captures)),
      base::BindOnce(
          [](base::WeakPtr<LibraryPanel> self,
             std::set<base::FilePath> missing) {
            if (self && missing != self->missing_) {
              self->missing_ = std::move(missing);
              self->RefreshLater();
            }
          },
          weak_factory_.GetWeakPtr()));
}

void LibraryPanel::OnThumbnail(const base::FilePath& path,
                               gfx::ImageSkia picture) {
  thumbnails_[path] = picture;
  for (views::View* grid : list_->children()) {
    for (views::View* child : grid->children()) {
      if (auto* tile = views::AsViewClass<MediaTile>(child);
          tile && tile->path() == path) {
        tile->SetPicture(picture);
      }
    }
  }
}

void LibraryPanel::BuildArchive() {
  std::vector<spaces::ArchivedTab> tabs = controller_->ArchivedTabs();
  const bool any = !tabs.empty();
  std::erase_if(tabs, [this](const spaces::ArchivedTab& tab) {
    return !Matches(base::UTF8ToUTF16(base::StrCat({tab.title, " ", tab.url})));
  });
  tabs.resize(std::min(tabs.size(), kMaxRows));
  std::string contents;
  for (const spaces::ArchivedTab& tab : tabs) {
    contents += base::StrCat(
        {base::NumberToString(tab.archived.InMillisecondsSinceUnixEpoch()),
         tab.url, "\n"});
  }
  if (!Start(contents)) {
    return;
  }
  if (any) {
    SetHeadingAction(Icon::kForget, Tr(u"Vider les archives…"),
                     base::BindRepeating(&LibraryPanel::AskClearArchive,
                                         base::Unretained(this)));
  }
  std::u16string day;
  for (const spaces::ArchivedTab& tab : tabs) {
    AddDay(DaySection(tab.archived), &day);
    const GURL url(tab.url);
    const std::u16string site = base::UTF8ToUTF16(boosts::SiteOf(url));
    LibraryRow::Look look{
        .title = tab.title.empty() ? site : base::UTF8ToUTF16(tab.title),
        .detail = site + u" · " + ArchivedWhen(tab.archived)};
    for (const spaces::Space& space : controller_->spaces()) {
      if (space.id == tab.space_id) {
        look.dot = spaces::AccentColor(space.hue);
      }
    }
    // Posted: the list is rebuilt, this row included.
    auto later = [&](auto run) {
      return base::BindRepeating(
          [](base::WeakPtr<SpacesController> c,
             void (*run)(SpacesController*, const spaces::ArchivedTab&),
             const spaces::ArchivedTab& tab) {
            base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE, base::BindOnce(
                               [](base::WeakPtr<SpacesController> c,
                                  void (*run)(SpacesController*,
                                              const spaces::ArchivedTab&),
                                  const spaces::ArchivedTab& tab) {
                                 if (c) {
                                   run(c.get(), tab);
                                 }
                               },
                               c, run, tab));
          },
          controller_->GetWeakPtr(), run, tab);
    };
    auto* row = list_->AddChildView(std::make_unique<LibraryRow>(
        std::move(look),
        later(+[](SpacesController* c, const spaces::ArchivedTab& tab) {
          c->RestoreArchived(tab);
        })));
    row->SetAction(
        std::make_unique<CardIconButton>(
            Icon::kX, Tr(u"Retirer des archives"),
            later(+[](SpacesController* c, const spaces::ArchivedTab& tab) {
              spaces::RemoveFromArchive(c->profile()->GetPrefs(), tab.url,
                                        tab.archived);
            })),
        /*on_hover=*/true);
    FetchIcon(url, row);
  }
  if (tabs.empty()) {
    AddEmpty(
        Tr(u"Les onglets que vous n’utilisez plus viennent ici tout "
           u"seuls. Un clic les rouvre."));
  }
}

void LibraryPanel::AskClearArchive() {
  if (!heading_action_ || BroMenu::ClosedJustNow()) {
    return;
  }
  BroMenu::ShowBelow(
      heading_action_,
      base::BindRepeating(
          [](base::WeakPtr<SpacesController> c) {
            BroMenu::Page page{.title = Tr(u"Vider les archives")};
            page.text =
                Tr(u"Les onglets archivés de tous les Spaces seront oubliés.");
            page.items.push_back({.text = Tr(u"Vider"),
                                  .icon = Icon::kForget,
                                  .run = base::BindRepeating(
                                      [](base::WeakPtr<SpacesController> c) {
                                        if (!c) {
                                          return;
                                        }
                                        std::set<std::string> ids;
                                        for (const spaces::ArchivedTab& tab :
                                             c->ArchivedTabs()) {
                                          ids.insert(tab.space_id);
                                        }
                                        for (const std::string& id : ids) {
                                          spaces::ClearArchive(
                                              c->profile()->GetPrefs(), id);
                                        }
                                      },
                                      c)});
            return page;
          },
          controller_->GetWeakPtr()),
      spaces::AccentColor(controller_->active_space().hue));
}

void LibraryPanel::BuildBoosts() {
  std::vector<std::pair<std::string, boosts::Boost>> all = boosts::AllBoosts(
      controller_->profile()->GetPrefs()->GetDict(boosts::kBoostsPref));
  std::erase_if(all, [this](const std::pair<std::string, boosts::Boost>& one) {
    return !Matches(base::UTF8ToUTF16(one.first) + u" " +
                    BoostSummary(one.second));
  });
  tabs::TabInterface* active = controller_->ActiveTab();
  const bool here =
      active && !SiteBoost::EditableSite(active->GetContents()).empty();
  // Not whether they are on: their switch moves alone.
  std::string contents = here ? "+" : "-";
  for (const auto& [site, boost] : all) {
    contents +=
        base::StrCat({site, " ", base::UTF16ToUTF8(BoostSummary(boost)), "\n"});
  }
  if (!Start(contents)) {
    return;
  }
  if (here) {
    SetHeadingAction(Icon::kPlus, Tr(u"Boost pour le site affiché"),
                     base::BindRepeating(
                         [](BrowserView* view, SpacesController* controller) {
                           BoostPanel::Show(view, controller);
                         },
                         base::Unretained(browser_view_.get()),
                         base::Unretained(controller_.get())));
  }
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  for (const auto& [site, boost] : all) {
    const std::u16string name = base::UTF8ToUTF16(site);
    const GURL url("https://" + site + "/");
    auto* row = list_->AddChildView(std::make_unique<LibraryRow>(
        LibraryRow::Look{.title = name, .detail = BoostSummary(boost)},
        base::BindRepeating(&SpacesController::OpenInNewTab,
                            controller_->GetWeakPtr(), url)));
    auto toggle = std::make_unique<views::ToggleButton>();
    toggle->SetIsOn(boost.enabled);
    toggle->SetThumbOnColor(SK_ColorWHITE);
    toggle->SetTrackOnColor(accent);
    toggle->GetViewAccessibility().SetName(name);
    toggle->SetCallback(base::BindRepeating(
        [](views::ToggleButton* toggle, base::WeakPtr<SpacesController> c,
           const std::string& site) {
          if (c) {
            boosts::Boost boost = SiteBoost::Of(c->profile(), site);
            boost.enabled = toggle->GetIsOn();
            SiteBoost::Save(c->profile(), site, boost);
          }
        },
        base::Unretained(toggle.get()), controller_->GetWeakPtr(), site));
    row->SetAction(std::move(toggle), /*on_hover=*/false);
    FetchIcon(url, row);
  }
  if (all.empty()) {
    AddEmpty(here ? Tr(u"Un Boost change les couleurs ou la police d’un site, "
                       u"ou masque ce qui gêne. + en fait un pour le site "
                       u"affiché.")
                  : Tr(u"Un Boost change les couleurs ou la police d’un site, "
                       u"ou masque ce qui gêne. Ouvrez un site pour lui en "
                       u"faire un."));
  }
}

void LibraryPanel::BuildSpaces() {
  std::map<std::string, size_t> open;
  for (const auto& [tab, space] : controller_->AllTabs()) {
    if (space) {
      ++open[space->id];
    }
  }
  std::string contents = controller_->active_space().id;
  for (const spaces::Space& space : controller_->spaces()) {
    contents += base::StrCat({space.id, space.name, space.icon,
                              base::NumberToString(space.hue), " ",
                              base::NumberToString(CountSites(space.pinned)),
                              " ", base::NumberToString(open[space.id]), "\n"});
  }
  if (!Start(contents)) {
    return;
  }
  SetHeadingAction(Icon::kPlus, Tr(u"Nouveau Space"),
                   base::BindRepeating(&SpacesController::AddSpace,
                                       controller_->GetWeakPtr()));
  bool found = false;
  for (const spaces::Space& space : controller_->spaces()) {
    if (!Matches(base::UTF8ToUTF16(space.name))) {
      continue;
    }
    found = true;
    const std::optional<Icon> icon = SpaceIconFromName(space.icon);
    const std::u16string emoji = SpaceEmoji(space.icon);
    const bool shown = space.id == controller_->active_space().id;
    list_->AddChildView(std::make_unique<LibraryRow>(
        LibraryRow::Look{
            .title = base::UTF8ToUTF16(space.name),
            .detail = SpaceDetail(CountSites(space.pinned), open[space.id]),
            .icon = icon,
            .emoji = emoji,
            .pastille = !icon && emoji.empty(),
            .color = spaces::AccentColor(space.hue),
            .selected = shown},
        shown
            ? views::Button::PressedCallback(close_)
            : base::BindRepeating(
                  [](base::WeakPtr<SpacesController> c, const std::string& id) {
                    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                        FROM_HERE,
                        base::BindOnce(&SpacesController::ActivateSpace, c,
                                       id));
                  },
                  controller_->GetWeakPtr(), space.id)));
  }
  if (!found) {
    AddEmpty(std::u16string());
  }
}

void LibraryPanel::FetchIcon(const GURL& url, views::View* view) {
  auto* row = views::AsViewClass<LibraryRow>(view);
  if (!row || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  if (auto it = icons_.find(std::string(url.host())); it != icons_.end()) {
    row->SetImage(it->second);
    return;
  }
  FetchSiteIcon(
      controller_->profile(), url,
      base::BindOnce(
          [](base::WeakPtr<LibraryPanel> self, std::string host,
             std::unique_ptr<views::ViewTracker> row, ui::ImageModel image) {
            if (!self || image.IsEmpty()) {
              return;
            }
            self->icons_[host] = image;
            if (row->view()) {
              static_cast<LibraryRow*>(row->view())->SetImage(image);
            }
          },
          weak_factory_.GetWeakPtr(), std::string(url.host()),
          std::make_unique<views::ViewTracker>(row)),
      &icon_tracker_);
}

BEGIN_METADATA(LibraryPanel)
END_METADATA

}  // namespace bro
