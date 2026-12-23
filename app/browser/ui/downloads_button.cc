#include "bro/browser/ui/downloads_button.h"

#include <map>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/download_names.h"
#include "bro/browser/ui/download_toast.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/download/download_prefs.h"
#include "chrome/browser/download/drag_download_item.h"
#include "chrome/browser/platform_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/download/public/common/download_item.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/download_manager.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/cascading_property.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// A download's number here: each profile's manager counts from 1.
uint32_t DownloadKey(const download::DownloadItem* item) {
  static base::NoDestructor<std::map<std::string, uint32_t>> keys;
  return keys->try_emplace(item->GetGuid(), keys->size() + 1).first->second;
}

// The panel: 300 px, 6 px inside; rows of 48 px (a 24 × 30 file, 26 px
// buttons) like the proposition's cards, without their own card; footer rows
// of 28 px, like BroMenu's.
constexpr int kPanelWidth = 300;
constexpr int kPanelPadding = 6;
constexpr int kPanelRadius = 12;
constexpr int kHeaderHeight = 32;
constexpr int kRowHeight = 48;
constexpr int kRowGap = 4;  // Rows apart, as the proposition's cards.
constexpr int kRowPadding = 8;
constexpr int kFooterHeight = 28;
constexpr int kEmptyHeight = 44;
// Rows in the panel; the others are on the downloads page (⇧⌘J).
constexpr size_t kListed = 6;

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

// The handoff's blue (the ring, the flash, the dot).
constexpr SkColor kBlue = SkColorSetRGB(0x00, 0x57, 0xFF);
// The flash: the check 800 ms; the wave 700 ms, to 1.9 times the ring.
constexpr base::TimeDelta kFlash = base::Milliseconds(800);
constexpr base::TimeDelta kWave = base::Milliseconds(700);
constexpr base::TimeDelta kCheckPop = base::Milliseconds(420);
// The card comes 260 ms after the end (the wave first).
constexpr base::TimeDelta kToastDelay = base::Milliseconds(260);

// The handoff's pop: 0.4 → 1.15 → 1.
float PopScale(float t) {
  if (t >= 1) {
    return 1;
  }
  if (t < 0.6f) {
    return 0.4f + 0.75f * gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                                     t / 0.6f);
  }
  return 1.15f - 0.15f * gfx::Tween::CalculateValue(gfx::Tween::EASE_IN_OUT,
                                                    (t - 0.6f) / 0.4f);
}

// The flash's wave: a 2 px ring growing from the button's and fading.
class Wave : public views::View {
  METADATA_HEADER(Wave, views::View)

 public:
  static constexpr int kSize = 52;

  Wave() : start_(base::TimeTicks::Now()) {
    SetCanProcessEventsWithinSubtree(false);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const float t = std::clamp(
        static_cast<float>((base::TimeTicks::Now() - start_) / kWave), 0.0f,
        1.0f);
    const float eased =
        gfx::Tween::CalculateValue(gfx::Tween::FAST_OUT_SLOW_IN, t);
    const float scale = 1 + 0.9f * eased;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(2 * scale);
    flags.setColor(SkColorSetA(kBlue, static_cast<uint8_t>(0.9f * (1 - t) * 255)));
    canvas->DrawCircle(gfx::PointF(width() / 2.0f, height() / 2.0f),
                       12 * scale, flags);
  }

 private:
  const base::TimeTicks start_;
};

BEGIN_METADATA(Wave)
END_METADATA

void DrawText(gfx::Canvas* canvas,
              const std::u16string& text,
              const gfx::FontList& font,
              SkColor color,
              const gfx::Rect& rect) {
  canvas->DrawStringRectWithFlags(
      text, font, color, rect,
      gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

const gfx::FontList& NameFont() {
  static const base::NoDestructor<gfx::FontList> font(
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  return *font;
}
const gfx::FontList& SmallFont() {
  static const base::NoDestructor<gfx::FontList> font(
      gfx::FontList().DeriveWithSizeDelta(-2));
  return *font;
}

// "42 Mo", "850 Ko", "1,2 Go" (decimal units, as the Finder's).
struct Unit {
  double size;
  const char16_t* name;
};
Unit UnitFor(int64_t bytes) {
  if (bytes >= 1'000'000'000) {
    return {1e9, u"Go"};
  }
  if (bytes >= 1'000'000) {
    return {1e6, u"Mo"};
  }
  return {1e3, u"Ko"};
}
std::u16string Number(int64_t bytes, Unit unit) {
  const double value = std::max(bytes / unit.size, bytes > 0 ? 0.1 : 0.0);
  const int tenths = static_cast<int>(std::round(value * 10));
  if (value < 10 && tenths % 10 != 0) {
    return base::NumberToString16(tenths / 10) + (IsFrench() ? u"," : u".") +
           base::NumberToString16(tenths % 10);
  }
  return base::NumberToString16(static_cast<int64_t>(std::round(value)));
}
std::u16string FormatSize(int64_t bytes) {
  const Unit unit = UnitFor(bytes);
  return Number(bytes, unit) + u" " + Tr(unit.name);
}

// "encore 6 s", "encore 2 min", "encore 1 h".
std::u16string Left(base::TimeDelta left) {
  if (left < base::Minutes(1)) {
    return Tr(u"encore $1 s",
              {base::NumberToString16(std::max<int64_t>(1, left.InSeconds()))});
  }
  if (left < base::Hours(1)) {
    return Tr(u"encore $1 min", {base::NumberToString16(left.InMinutes())});
  }
  return Tr(u"encore $1 h", {base::NumberToString16(left.InHours())});
}

// "à l'instant", "il y a 12 min", "il y a 2 j": when a download finished.
std::u16string Ago(base::Time time) {
  const base::TimeDelta ago = base::Time::Now() - time;
  if (ago < base::Minutes(1)) {
    return Tr(u"à l'instant");
  }
  if (ago < base::Hours(1)) {
    return Tr(u"il y a $1 min", {base::NumberToString16(ago.InMinutes())});
  }
  if (ago < base::Days(1)) {
    return Tr(u"il y a $1 h", {base::NumberToString16(ago.InHours())});
  }
  return Tr(u"il y a $1 j", {base::NumberToString16(ago.InDays())});
}

std::u16string NameOf(const download::DownloadItem* item) {
  std::u16string name = item->GetFileNameToReportUser().LossyDisplayName();
  if (name.empty()) {
    name = base::UTF8ToUTF16(item->GetURL().ExtractFileName());
  }
  return name.empty() ? Tr(u"Téléchargement") : name;
}

// "PDF", "XLSX": the file's badge (4 letters at most).
std::u16string ExtensionOf(const download::DownloadItem* item) {
  std::u16string extension =
      item->GetFileNameToReportUser().FinalExtension().empty()
          ? std::u16string()
          : base::UTF8ToUTF16(
                item->GetFileNameToReportUser().FinalExtension().substr(1));
  extension = base::ToUpperASCII(extension);
  return extension.size() > 4 ? extension.substr(0, 4) : extension;
}

// The badge's color by kind of file: documents, sheets, slides, images,
// media, archives.
SkColor FileColor(const download::DownloadItem* item) {
  const std::string extension =
      base::ToLowerASCII(base::UTF16ToUTF8(ExtensionOf(item)));
  auto in = [&extension](std::initializer_list<std::string_view> list) {
    return std::ranges::find(list, extension) != list.end();
  };
  if (in({"pdf"})) {
    return SkColorSetRGB(0xE5, 0x48, 0x4D);
  }
  if (in({"doc", "docx", "page", "rtf", "txt", "md", "odt"})) {
    return SkColorSetRGB(0x12, 0x89, 0xE7);
  }
  if (in({"xls", "xlsx", "csv", "numb", "ods", "tsv"})) {
    return SkColorSetRGB(0x30, 0xA4, 0x6C);
  }
  if (in({"ppt", "pptx", "key", "odp"})) {
    return SkColorSetRGB(0xF7, 0x6B, 0x15);
  }
  if (in({"jpg", "jpeg", "png", "gif", "heic", "webp", "svg", "tiff", "tif",
          "bmp", "avif"})) {
    return SkColorSetRGB(0x3E, 0x63, 0xDD);
  }
  if (in({"mp3", "wav", "m4a", "flac", "aac", "ogg", "mp4", "mov", "mkv",
          "webm", "avi", "m4v"})) {
    return SkColorSetRGB(0x8F, 0x6C, 0xE0);
  }
  if (in({"zip", "rar", "7z", "gz", "tar", "dmg", "pkg", "iso", "xz", "bz2",
          "tgz"})) {
    return SkColorSetRGB(0xD9, 0x95, 0x1F);
  }
  return SkColorSetRGB(0x8B, 0x8D, 0x98);
}

bool NeedsDecision(const download::DownloadItem* item) {
  return item->GetState() == download::DownloadItem::IN_PROGRESS &&
         (item->IsDangerous() || item->IsInsecure());
}

// "Garder": a small text button on a row.
class TextButton : public views::Button {
  METADATA_HEADER(TextButton, views::Button)

 public:
  TextButton(std::u16string text, PressedCallback callback)
      : views::Button(std::move(callback)), text_(std::move(text)) {
    GetViewAccessibility().SetName(text_);
    SetPreferredSize(gfx::Size(
        gfx::GetStringWidth(text_, SmallFont().DeriveWithWeight(
                                       gfx::Font::Weight::MEDIUM)) +
            18,
        CardIconButton::kSize - 4));
    SetInstallFocusRingOnFocus(false);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(GetState() == STATE_HOVERED || GetState() == STATE_PRESSED
                       ? (dark ? tokens::kHoverStrongDark
                               : tokens::kHoverStrongLight)
                       : Hover(dark));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.0f,
                          flags);
    canvas->DrawStringRectWithFlags(
        text_, SmallFont().DeriveWithWeight(gfx::Font::Weight::MEDIUM),
        Fg(dark), GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const std::u16string text_;
};

BEGIN_METADATA(TextButton)
END_METADATA

}  // namespace

// CardIconButton --------------------------------------------------------------

CardIconButton::CardIconButton(Icon icon,
                               std::u16string tooltip,
                               PressedCallback callback)
    : views::Button(std::move(callback)), icon_(icon) {
  motion::FadeHover(this);
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(tooltip);
  SetPreferredSize(gfx::Size(kSize, kSize));
  SetInstallFocusRingOnFocus(false);
}

CardIconButton::~CardIconButton() = default;

void CardIconButton::SetIcon(Icon icon, std::u16string tooltip) {
  if (icon == icon_) {
    return;
  }
  icon_ = icon;
  SetTooltipText(tooltip);
  GetViewAccessibility().SetName(tooltip);
  SchedulePaint();
}

void CardIconButton::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  if (const double hover =
          GetState() == STATE_PRESSED ? 1 : hover_animation().GetCurrentValue();
      hover > 0) {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(motion::Part(Hover(dark), hover));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusRow,
                          flags);
  }
  const bool filled =
      icon_ == Icon::kPlay || icon_ == Icon::kPause || icon_ == Icon::kNext;
  PaintIcon(canvas, icon_,
            gfx::RectF((width() - 15) / 2.0f, (height() - 15) / 2.0f, 15, 15),
            filled ? Fg(dark) : Fg2(dark));
}

BEGIN_METADATA(CardIconButton)
END_METADATA

// A download in the panel: the file with its kind, its name, where it is,
// and what can be done with it.
class DownloadsButton::Row : public views::Button {
  METADATA_HEADER(Row, views::Button)

 public:
  Row(DownloadsButton* owner, download::DownloadItem* item, bool fresh)
      : views::Button(
            base::BindRepeating(&Row::Pressed, base::Unretained(this))),
        owner_(owner),
        id_(DownloadKey(item)),
        fresh_(fresh) {
    SetNotifyEnterExitOnChild(true);
    SetInstallFocusRingOnFocus(false);
    keep_ = AddChildView(std::make_unique<TextButton>(
        Tr(u"Garder"),
        base::BindRepeating(&Row::Keep, base::Unretained(this))));
    retry_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kReload, Tr(u"Réessayer"),
        base::BindRepeating(&Row::Retry, base::Unretained(this))));
    reveal_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kSearch, Tr(u"Afficher dans le Finder"),
        base::BindRepeating(&Row::Reveal, base::Unretained(this))));
    close_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kX, Tr(u"Annuler le téléchargement"),
        base::BindRepeating(&Row::Close, base::Unretained(this))));
    Update(item);
  }

  uint32_t id() const { return id_; }

  void Update(download::DownloadItem* item) {
    name_ = NameOf(item);
    file_name_ = item->GetFileNameToReportUser();
    extension_ = ExtensionOf(item);
    color_ = FileColor(item);
    state_ = item->GetState();
    progress_ = -1;
    const bool decision = NeedsDecision(item);
    danger_ = decision;
    bar_ = state_ == download::DownloadItem::IN_PROGRESS && !decision;
    const int64_t received = item->GetReceivedBytes();
    const int64_t total = item->GetTotalBytes();
    if (decision) {
      status_ = Tr(u"Ce fichier peut être dangereux");
    } else if (state_ == download::DownloadItem::IN_PROGRESS) {
      std::u16string done =
          total > 0 ? Tr(u"$1 sur $2",
                         {FormatSize(received), Number(total, UnitFor(total))})
          : received > 0 ? FormatSize(received)
                         : Tr(u"En attente");
      // "18 Mo sur 42 Mo" reads "18 sur 42 Mo" when the units differ.
      if (total > 0 && UnitFor(received).name != UnitFor(total).name) {
        done = Tr(u"$1 sur $2",
                  {Number(received, UnitFor(total)), FormatSize(total)});
      }
      base::TimeDelta left;
      if (item->IsPaused()) {
        status_ = Tr(u"En pause") + u" · " + done;
      } else if (received > 0 && item->TimeRemaining(&left)) {
        status_ = done + u" · " + Left(left);
      } else {
        status_ = done;
      }
      progress_ = item->PercentComplete();
    } else if (state_ == download::DownloadItem::COMPLETE) {
      status_ = FormatSize(std::max(total, received)) + u" · " +
                Ago(item->GetEndTime());
    } else {
      status_ = item->CanResume() ? Tr(u"Interrompu · réessayer")
                                  : Tr(u"Échec du téléchargement");
    }
    keep_->SetVisible(decision);
    retry_->SetVisible(state_ == download::DownloadItem::INTERRUPTED &&
                       item->CanResume());
    reveal_->SetVisible(state_ == download::DownloadItem::COMPLETE &&
                        IsMouseHovered());
    close_->SetVisible(state_ != download::DownloadItem::COMPLETE);
    close_->SetIcon(Icon::kX, state_ == download::DownloadItem::IN_PROGRESS &&
                                      !decision
                                  ? Tr(u"Annuler le téléchargement")
                                  : Tr(u"Retirer"));
    SetTooltipText(state_ == download::DownloadItem::COMPLETE
                       ? Tr(u"Ouvrir · ⌘-clic : afficher dans le Finder")
                       : std::u16string());
    GetViewAccessibility().SetName(name_ + u", " + status_);
    InvalidateLayout();
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(0), kRowHeight);
  }

  void Layout(PassKey) override {
    int x = width() - 6;
    for (views::View* button :
         {static_cast<views::View*>(close_), static_cast<views::View*>(reveal_),
          static_cast<views::View*>(retry_), static_cast<views::View*>(keep_)}) {
      if (!button->GetVisible()) {
        continue;
      }
      const gfx::Size size = button->GetPreferredSize();
      x -= size.width();
      button->SetBounds(x, (height() - size.height()) / 2, size.width(),
                        size.height());
      x -= 2;
    }
    text_right_ = x - 4;
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    if (state_ == download::DownloadItem::COMPLETE) {
      reveal_->SetVisible(true);
      InvalidateLayout();
    }
  }

  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    reveal_->SetVisible(false);
    InvalidateLayout();
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    press_point_ = event.location();
    return views::Button::OnMousePressed(event);
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    download::DownloadItem* item = owner_->Find(id_);
    if (!item || item->GetState() != download::DownloadItem::COMPLETE ||
        !event.IsOnlyLeftMouseButton() ||
        !ExceededDragThreshold(event.location() - press_point_)) {
      return views::Button::OnMouseDragged(event);
    }
    // The file itself: to the Finder, Mail, a page. The panel stays (its
    // window is the drag's source); it closes when it loses the focus.
    SetState(STATE_NORMAL);
    DragDownloadItem(item, nullptr, GetWidget()->GetNativeView());
    return true;
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const bool hovered = GetState() == STATE_HOVERED ||
                         GetState() == STATE_PRESSED || IsMouseHovered();
    if (hovered || fresh_) {
      // New since the panel was last opened: the accent's tint.
      flags.setColor(hovered ? Hover(dark)
                             : SkColorSetA(owner_->Accent(), dark ? 0x26 : 0x1A));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusRow + 1,
                            flags);
    }
    PaintFileGlyph(canvas,
                   gfx::RectF(kRowPadding, (height() - 30) / 2.0f, 24, 30),
                   color_, dark, extension_.empty() ? u"·" : extension_);
    const int text_x = kRowPadding + 24 + 10;
    const int text_w = std::max(0, text_right_ - text_x);
    const int name_h = NameFont().GetHeight();
    const int small_h = SmallFont().GetHeight();
    const int block = name_h + 2 + small_h + (bar_ ? 8 : 0);
    const int top = (height() - block) / 2;
    // "Rapport-an…2026.pdf": the extension stays.
    DrawText(canvas,
             file_name_.empty()
                 ? name_
                 : gfx::ElideFilename(file_name_, NameFont(), text_w),
             NameFont(), Fg(dark), gfx::Rect(text_x, top, text_w, name_h));
    DrawText(canvas, status_, SmallFont(), danger_ ? tokens::kBadge : Fg3(dark),
             gfx::Rect(text_x, top + name_h + 2, text_w, small_h));
    if (!bar_) {
      return;
    }
    // .prog: 3 px, the Space's accent on the hover tint.
    const gfx::RectF track(text_x, top + name_h + 2 + small_h + 5, text_w, 3);
    flags.setColor(dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight);
    canvas->DrawRoundRect(track, 1.5f, flags);
    if (progress_ > 0) {
      flags.setColor(owner_->Accent());
      canvas->DrawRoundRect(
          gfx::RectF(track.x(), track.y(), track.width() * progress_ / 100.0f,
                     track.height()),
          1.5f, flags);
    }
  }

 private:
  void Pressed(const ui::Event& event) {
    download::DownloadItem* item = owner_->Find(id_);
    if (!item || item->GetState() != download::DownloadItem::COMPLETE) {
      return;
    }
    if (event.IsCommandDown()) {
      item->ShowDownloadInShell();
    } else {
      item->OpenDownload();
    }
    owner_->ClosePanel();
  }
  void Keep() {
    if (download::DownloadItem* item = owner_->Find(id_)) {
      if (item->IsDangerous()) {
        item->ValidateDangerousDownload();
      } else if (item->IsInsecure()) {
        item->ValidateInsecureDownload();
      }
    }
  }
  void Retry() {
    if (download::DownloadItem* item = owner_->Find(id_)) {
      item->Resume(/*user_resume=*/true);
    }
  }
  void Reveal() {
    if (download::DownloadItem* item = owner_->Find(id_)) {
      item->ShowDownloadInShell();
    }
    owner_->ClosePanel();
  }
  void Close() {
    download::DownloadItem* item = owner_->Find(id_);
    if (!item) {
      return;
    }
    if (NeedsDecision(item)) {
      item->Remove();  // A dangerous file is discarded.
    } else if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
      item->Cancel(/*user_cancel=*/true);
    } else {
      owner_->Dismiss(id_);
    }
  }

  const raw_ptr<DownloadsButton> owner_;
  const uint32_t id_;
  const bool fresh_;
  std::u16string name_;
  base::FilePath file_name_;
  std::u16string extension_;
  std::u16string status_;
  SkColor color_ = SK_ColorGRAY;
  download::DownloadItem::DownloadState state_ =
      download::DownloadItem::IN_PROGRESS;
  int progress_ = -1;
  bool danger_ = false;
  bool bar_ = false;
  int text_right_ = 0;
  gfx::Point press_point_;
  raw_ptr<TextButton> keep_ = nullptr;
  raw_ptr<CardIconButton> retry_ = nullptr;
  raw_ptr<CardIconButton> reveal_ = nullptr;
  raw_ptr<CardIconButton> close_ = nullptr;
};

BEGIN_METADATA(DownloadsButton, Row)
END_METADATA

// "Ouvrir la Bibliothèque", "Vider la liste": BroMenu's rows.
class DownloadsButton::FooterRow : public views::Button {
  METADATA_HEADER(FooterRow, views::Button)

 public:
  FooterRow(Icon icon,
            std::u16string text,
            std::u16string trailing,
            PressedCallback callback)
      : views::Button(std::move(callback)),
        icon_(icon),
        text_(std::move(text)),
        trailing_(std::move(trailing)) {
    SetInstallFocusRingOnFocus(false);
    GetViewAccessibility().SetName(text_);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(0), kFooterHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(Hover(dark));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusRow,
                            flags);
    }
    PaintIcon(canvas, icon_,
              gfx::RectF(kRowPadding + 4, (height() - 15) / 2.0f, 15, 15),
              Fg2(dark));
    const gfx::FontList font;
    const int trailing_w = gfx::GetStringWidth(trailing_, font);
    const int right = width() - kRowPadding;
    canvas->DrawStringRectWithFlags(
        trailing_, font, Fg3(dark),
        gfx::Rect(right - trailing_w, 0, trailing_w, height()),
        gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    const int x = kRowPadding + 4 + 15 + 10;
    DrawText(canvas, text_, font, Fg(dark),
             gfx::Rect(x, 0, std::max(0, right - trailing_w - 6 - x),
                       height()));
  }

 private:
  const Icon icon_;
  const std::u16string text_;
  const std::u16string trailing_;
};

BEGIN_METADATA(DownloadsButton, FooterRow)
END_METADATA

// The panel's contents: a title with the folder's button, the rows (or
// "Aucun téléchargement récent"), a separator and the footer.
class DownloadsButton::Panel : public views::View {
  METADATA_HEADER(Panel, views::View)

 public:
  Panel(DownloadsButton* owner, std::set<uint32_t> fresh)
      : owner_(owner), fresh_(std::move(fresh)) {
    folder_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kFolder, Tr(u"Ouvrir le dossier Téléchargements"),
        base::BindRepeating(&DownloadsButton::OpenFolder,
                            base::Unretained(owner))));
  }

  // Rebuilds the rows when the downloads they show change, updates them
  // otherwise. Returns whether the size changed.
  bool Update(const std::vector<download::DownloadItem*>& items) {
    bool same = items.size() == rows_.size();
    for (size_t i = 0; same && i < items.size(); ++i) {
      same = rows_[i]->id() == DownloadKey(items[i]);
    }
    const bool clearable = std::ranges::any_of(
        items, [](const download::DownloadItem* item) {
          return item->GetState() == download::DownloadItem::COMPLETE;
        });
    if (same && clearable == (clear_ != nullptr) && all_) {
      for (size_t i = 0; i < items.size(); ++i) {
        rows_[i]->Update(items[i]);
      }
      return false;
    }
    std::vector<raw_ptr<Row>> old;
    old.swap(rows_);
    for (raw_ptr<Row>& row : old) {
      Row* view = row;
      row = nullptr;
      RemoveChildViewT(view);
    }
    for (download::DownloadItem* item : items) {
      rows_.push_back(AddChildView(std::make_unique<Row>(
          owner_, item, fresh_.contains(DownloadKey(item)))));
    }
    if (!all_) {
      all_ = AddChildView(std::make_unique<FooterRow>(
          Icon::kLibrary, Tr(u"Ouvrir la Bibliothèque"), std::u16string(),
          base::BindRepeating(&DownloadsButton::OpenLibrary,
                              base::Unretained(owner_))));
    }
    if (clearable && !clear_) {
      clear_ = AddChildView(std::make_unique<FooterRow>(
          Icon::kX, Tr(u"Vider la liste"), std::u16string(),
          base::BindRepeating(&DownloadsButton::ClearList,
                              base::Unretained(owner_))));
    } else if (!clearable && clear_) {
      FooterRow* view = clear_;
      clear_ = nullptr;
      RemoveChildViewT(view);
    }
    InvalidateLayout();
    SchedulePaint();
    return true;
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int rows = static_cast<int>(rows_.size());
    int height = kHeaderHeight + (rows == 0 ? kEmptyHeight
                                            : kRowHeight * rows +
                                                  kRowGap * (rows - 1));
    height += 9 + kFooterHeight * (clear_ ? 2 : 1);
    return gfx::Size(kPanelWidth - 2 * kPanelPadding, height);
  }

  void Layout(PassKey) override {
    folder_->SetBounds(width() - CardIconButton::kSize - 2,
                       (kHeaderHeight - CardIconButton::kSize) / 2,
                       CardIconButton::kSize, CardIconButton::kSize);
    int y = kHeaderHeight;
    for (Row* row : rows_) {
      row->SetBounds(0, y, width(), kRowHeight);
      y += kRowHeight + kRowGap;
    }
    if (!rows_.empty()) {
      y -= kRowGap;
    }
    if (rows_.empty()) {
      y += kEmptyHeight;
    }
    separator_y_ = y + 4;
    y += 9;
    for (views::View* row : {static_cast<views::View*>(all_),
                             static_cast<views::View*>(clear_)}) {
      if (row) {
        row->SetBounds(0, y, width(), kFooterHeight);
        y += kFooterHeight;
      }
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    const bool dark = IsDarkTheme(this);
    DrawText(canvas, Tr(u"Téléchargements"),
             gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
             Fg(dark),
             gfx::Rect(kRowPadding, 0, width() - 2 * kRowPadding, kHeaderHeight));
    if (rows_.empty()) {
      canvas->DrawStringRectWithFlags(
          Tr(u"Aucun téléchargement récent"), gfx::FontList(), Fg3(dark),
          gfx::Rect(0, kHeaderHeight, width(), kEmptyHeight),
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
    cc::PaintFlags flags;
    flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
    canvas->DrawRect(gfx::RectF(kRowPadding, separator_y_,
                                width() - 2 * kRowPadding, 1),
                     flags);
  }

  size_t rows() const { return rows_.size(); }

 private:
  const raw_ptr<DownloadsButton> owner_;
  const std::set<uint32_t> fresh_;
  raw_ptr<CardIconButton> folder_ = nullptr;
  std::vector<raw_ptr<Row>> rows_;
  raw_ptr<FooterRow> all_ = nullptr;
  raw_ptr<FooterRow> clear_ = nullptr;
  int separator_y_ = 0;
};

BEGIN_METADATA(DownloadsButton, Panel)
END_METADATA

// DownloadsButton -------------------------------------------------------------

DownloadsButton::DownloadsButton(BrowserView* browser_view,
                                 SpacesController* controller)
    : views::Button(base::BindRepeating(&DownloadsButton::Pressed,
                                        base::Unretained(this))),
      browser_view_(browser_view),
      controller_(controller) {
  SetInstallFocusRingOnFocus(false);
  SetTooltipText(Tr(u"Téléchargements"));
  GetViewAccessibility().SetName(Tr(u"Téléchargements"));
  SetPreferredSize(gfx::Size(kSize, kSize));

  Profile* profile = controller_->profile();
  for (Profile* each : profiles::Loaded(profile)) {
    Watch(each);
  }
  profile_loaded_ = profiles::AddLoadedCallback(base::BindRepeating(
      [](DownloadsButton* button, Profile* loaded) {
        if (profiles::WindowProfileOf(loaded) ==
            button->controller_->profile()) {
          button->Watch(loaded);
          button->Changed();
        }
      },
      base::Unretained(this)));
  prefs_.Init(profile->GetPrefs());
  prefs_.Add(spaces::kDownloadsClearedPref,
             base::BindRepeating(&DownloadsButton::Changed,
                                 base::Unretained(this)));

  // Development aid: --bro-downloads-test=ACTION:S;... after S seconds:
  // "open" opens the panel, "close" closes it, "log" only logs.
  for (std::string_view step : base::SplitStringPiece(
           base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
               "bro-downloads-test"),
           ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const std::vector<std::string> parts = base::SplitString(
        step, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    int seconds = 0;
    if (parts.size() != 2 || !base::StringToInt(parts[1], &seconds)) {
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<DownloadsButton> button, std::string action) {
              if (!button) {
                return;
              }
              const std::optional<double> progress = button->Progress();
              LOG(ERROR) << "Bro downloads-test: " << action << " encours="
                         << button->InProgress().size() << " progression="
                         << (progress ? static_cast<int>(*progress * 100) : -1)
                         << " nonvus=" << button->unseen_.size()
                         << " liste=" << button->Listed().size()
                         << " panneau=" << (button->panel_ ? 1 : 0);
              if (action == "open" && !button->panel_widget_) {
                button->ShowPanel();
              } else if (action == "close") {
                button->ClosePanel();
              }
            },
            weak_factory_.GetWeakPtr(), parts[0]),
        base::Seconds(seconds));
  }
  Changed();
}

DownloadsButton::~DownloadsButton() {
  toast_delay_.Stop();
  flash_timer_.Stop();
  toast_ = nullptr;
  toast_widget_.reset();
  if (wave_ && wave_->parent()) {
    wave_->parent()->RemoveChildViewT(wave_.get());
  }
  wave_ = nullptr;
  if (panel_widget_) {
    panel_widget_->RemoveObserver(this);
  }
  panel_ = nullptr;
  panel_frame_ = nullptr;
  panel_widget_.reset();
  notifiers_.clear();
}

bool DownloadsButton::IsBusy() const {
  return !InProgress().empty() || !unseen_.empty();
}

SkColor DownloadsButton::Accent() const {
  return spaces::AccentColor(controller_->active_space().hue);
}

download::DownloadItem* DownloadsButton::Find(uint32_t id) const {
  for (download::DownloadItem* item : Everything()) {
    if (DownloadKey(item) == id) {
      return item;
    }
  }
  return nullptr;
}

void DownloadsButton::Watch(Profile* profile) {
  notifiers_.push_back(std::make_unique<download::AllDownloadItemNotifier>(
      profile->GetDownloadManager(), this));
}

std::vector<download::DownloadItem*> DownloadsButton::Everything() const {
  std::vector<download::DownloadItem*> items;
  for (const auto& notifier : notifiers_) {
    if (content::DownloadManager* manager = notifier->GetManager()) {
      content::DownloadManager::DownloadVector all;
      manager->GetAllDownloads(&all);
      items.insert(items.end(), all.begin(), all.end());
    }
  }
  return items;
}

void DownloadsButton::Dismiss(uint32_t id) {
  dismissed_.insert(id);
  unseen_.erase(id);
  Changed();
}

void DownloadsButton::OnDownloadCreated(content::DownloadManager* manager,
                                        download::DownloadItem* item) {
  OnDownloadUpdated(manager, item);
}

void DownloadsButton::OnDownloadUpdated(content::DownloadManager* manager,
                                        download::DownloadItem* item) {
  if (item->IsTransient()) {
    return;
  }
  const uint32_t id = DownloadKey(item);
  switch (item->GetState()) {
    case download::DownloadItem::IN_PROGRESS:
      session_.insert(id);
      if (NeedsDecision(item) && !panel_) {
        unseen_.insert(id);
      }
      break;
    case download::DownloadItem::COMPLETE:
    case download::DownloadItem::INTERRUPTED:
      if (session_.contains(id) && !panel_ && !dismissed_.contains(id)) {
        unseen_.insert(id);
      }
      if (session_.contains(id) && !announced_.contains(id)) {
        announced_.insert(id);
        Finished(id, item->GetState() == download::DownloadItem::INTERRUPTED);
        MaybeNameDownload(prefs_.prefs(), item);
      }
      break;
    case download::DownloadItem::CANCELLED:
      session_.erase(id);
      unseen_.erase(id);
      break;
    default:
      break;
  }
  Changed();
}

void DownloadsButton::OnDownloadRemoved(content::DownloadManager* manager,
                                        download::DownloadItem* item) {
  session_.erase(DownloadKey(item));
  unseen_.erase(DownloadKey(item));
  // Still in the manager while it notifies.
  removed_ = DownloadKey(item);
  Changed();
  removed_.reset();
}

std::vector<download::DownloadItem*> DownloadsButton::Listed() const {
  std::vector<download::DownloadItem*> items = FinishedSince(std::max(
      controller_->profile()->GetPrefs()->GetTime(
          spaces::kDownloadsClearedPref),
      base::Time::Now() - kRecentAge));
  if (items.size() > kListed) {
    items.resize(kListed);
  }
  return items;
}

std::vector<download::DownloadItem*> DownloadsButton::All() const {
  return FinishedSince(base::Time());
}

std::unique_ptr<views::View> DownloadsButton::MakeRow(
    download::DownloadItem* item) {
  return std::make_unique<Row>(this, item, /*fresh=*/false);
}

void DownloadsButton::UpdateRow(views::View* view) {
  auto* row = views::AsViewClass<Row>(view);
  download::DownloadItem* item = row ? Find(row->id()) : nullptr;
  if (item) {
    row->Update(item);
  }
}

void DownloadsButton::SetLibrary(base::RepeatingClosure toggle,
                                 base::RepeatingClosure changed) {
  toggle_library_ = std::move(toggle);
  changed_ = std::move(changed);
  Changed();
}

void DownloadsButton::SetLibraryOpen(bool open) {
  library_open_ = open;
  Changed();
}

void DownloadsButton::Pressed() {
  if (library_open_ || (!IsBusy() && !panel_widget_ && toggle_library_ &&
                        base::TimeTicks::Now() - panel_closed_ >=
                            base::Milliseconds(300))) {
    toggle_library_.Run();
    return;
  }
  ShowPanel();
}

std::vector<download::DownloadItem*> DownloadsButton::FinishedSince(
    base::Time since) const {
  std::vector<download::DownloadItem*> active;
  std::vector<download::DownloadItem*> done;
  for (download::DownloadItem* item : Everything()) {
    const uint32_t id = DownloadKey(item);
    if (item->IsTransient() || removed_ == id || dismissed_.contains(id)) {
      continue;
    }
    switch (item->GetState()) {
      case download::DownloadItem::IN_PROGRESS:
        active.push_back(item);
        break;
      case download::DownloadItem::INTERRUPTED:
        if (session_.contains(id)) {
          active.push_back(item);
        }
        break;
      case download::DownloadItem::COMPLETE:
        if (!item->GetFileExternallyRemoved() && item->GetEndTime() > since) {
          done.push_back(item);
        }
        break;
      default:
        break;
    }
  }
  std::ranges::sort(active, std::greater<>(),
                    &download::DownloadItem::GetStartTime);
  std::ranges::sort(done, std::greater<>(), &download::DownloadItem::GetEndTime);
  active.insert(active.end(), done.begin(), done.end());
  return active;
}

std::vector<download::DownloadItem*> DownloadsButton::InProgress() const {
  std::vector<download::DownloadItem*> items;
  for (download::DownloadItem* item : Everything()) {
    if (item->GetState() == download::DownloadItem::IN_PROGRESS &&
        !item->IsTransient() && !NeedsDecision(item) &&
        removed_ != DownloadKey(item)) {
      items.push_back(item);
    }
  }
  return items;
}

std::optional<double> DownloadsButton::Progress() const {
  int64_t received = 0;
  int64_t total = 0;
  for (const download::DownloadItem* item : InProgress()) {
    if (item->GetTotalBytes() <= 0) {
      return std::nullopt;
    }
    received += item->GetReceivedBytes();
    total += item->GetTotalBytes();
  }
  if (total <= 0) {
    return std::nullopt;
  }
  return std::clamp(static_cast<double>(received) / total, 0.0, 1.0);
}

void DownloadsButton::Changed() {
  const bool busy = IsBusy();
  const bool spin = !InProgress().empty() && !Progress();
  if (spin && !spin_timer_.IsRunning()) {
    spin_timer_.Start(FROM_HERE, base::Milliseconds(33),
                      base::BindRepeating(
                          [](DownloadsButton* button) {
                            button->spin_ = std::fmod(button->spin_ + 7, 360);
                            button->SchedulePaint();
                          },
                          base::Unretained(this)));
  } else if (!spin) {
    spin_timer_.Stop();
  }
  const std::optional<double> progress = Progress();
  SetTooltipText(
      !InProgress().empty() && progress
          ? Tr(u"Téléchargement… $1 %",
               {base::NumberToString16(static_cast<int>(*progress * 100))})
      : busy ? Tr(u"Téléchargements")
             : Tr(u"Bibliothèque"));
  std::u16string name =
      busy ? Tr(u"Téléchargements") : Tr(u"Bibliothèque");
  if (!unseen_.empty()) {
    name += u", " + Tr(u"$1 nouveaux",
                       {base::NumberToString16(unseen_.size())});
  }
  GetViewAccessibility().SetName(name);
  SchedulePaint();
  if (panel_ && panel_->Update(Listed())) {
    PlacePanel();
  }
  // The collapsed sidebar shows the button only while busy.
  if (busy != was_busy_ && parent()) {
    parent()->InvalidateLayout();
  }
  was_busy_ = busy;
  if (changed_) {
    changed_.Run();
  }
}

void DownloadsButton::PaintButtonContents(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED || panel_ ||
      library_open_) {
    flags.setColor(Hover(dark));
    gfx::RectF hover(GetLocalBounds());
    hover.Inset(2);
    canvas->DrawRoundRect(hover, tokens::kRadiusRow, flags);
  }
  const gfx::PointF center(width() / 2.0f, height() / 2.0f);
  const bool ring = !InProgress().empty();
  const std::optional<base::TimeDelta> flash = FlashTime();
  if (ring && !flash) {
    // The progress of every download, around the icon from 12 o'clock;
    // turning while a size is unknown.
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(2);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
    constexpr float kRadius = 11.5f;
    canvas->DrawCircle(center, kRadius, flags);
    const SkRect oval = SkRect::MakeLTRB(center.x() - kRadius,
                                         center.y() - kRadius,
                                         center.x() + kRadius,
                                         center.y() + kRadius);
    const std::optional<double> progress = Progress();
    SkPathBuilder arc;
    if (progress) {
      arc.addArc(oval, -90, std::max(4.0, *progress * 360));
    } else {
      arc.addArc(oval, spin_ - 90, 90);
    }
    flags.setColor(kBlue);
    canvas->DrawPath(arc.detach(), flags);
    flags.setStyle(cc::PaintFlags::kFill_Style);
  }
  const bool dot = !unseen_.empty() && !toast_ && !flash;
  if (flash) {
    // The end: a check popping in place of the icon.
    const float t =
        std::clamp(static_cast<float>(*flash / kCheckPop), 0.0f, 1.0f);
    const float scale = PopScale(t);
    gfx::ScopedCanvas scoped(canvas);
    canvas->sk_canvas()->translate(center.x(), center.y());
    canvas->sk_canvas()->scale(scale, scale);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.8f);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
    flags.setColor(SkColorSetA(
        kBlue, static_cast<uint8_t>(std::min(1.0f, t / 0.6f) * 255)));
    // The handoff's M3.5 8.4l3 3 6-6.4, about its 16 px box's center.
    SkPathBuilder check;
    check.moveTo(-4.5f, 0.4f);
    check.lineTo(-1.5f, 3.4f);
    check.lineTo(4.5f, -3);
    canvas->DrawPath(check.detach(), flags);
    return;
  }
  constexpr float kIcon = 16;
  // With something new, the downloads'; otherwise the library's.
  PaintIcon(canvas,
            ring || dot || panel_ ? Icon::kDownload : Icon::kLibrary,
            gfx::RectF(center.x() - kIcon / 2, center.y() - kIcon / 2, kIcon,
                       kIcon),
            ring || dot                ? kBlue
            : panel_ || library_open_ ? Fg(dark)
                                       : Fg2(dark));
  if (!dot) {
    return;
  }
  // Not seen: a 7 px blue dot at the top right (3 px in from the 28 px
  // drawn), ringed by the sidebar's color.
  const gfx::PointF at(center.x() + 14 - 3 - 3.5f, center.y() - 14 + 3 + 3.5f);
  flags.setColor(views::GetCascadingBackgroundColor(this));
  canvas->DrawCircle(at, 3.5f + 2, flags);
  flags.setColor(kBlue);
  canvas->DrawCircle(at, 3.5f, flags);
}

std::optional<base::TimeDelta> DownloadsButton::FlashTime() const {
  if (flash_start_.is_null()) {
    return std::nullopt;
  }
  const base::TimeDelta time = base::TimeTicks::Now() - flash_start_;
  return time < kFlash ? std::make_optional(time) : std::nullopt;
}

void DownloadsButton::Finished(uint32_t id, bool failed) {
  if (!failed && !gfx::Animation::PrefersReducedMotion()) {
    flash_start_ = base::TimeTicks::Now();
    if (!wave_ && parent()) {
      wave_ = parent()->AddChildView(std::make_unique<Wave>());
    }
    if (wave_) {
      gfx::Rect bounds(Wave::kSize, Wave::kSize);
      bounds.set_origin(this->bounds().CenterPoint() -
                        gfx::Vector2d(Wave::kSize / 2, Wave::kSize / 2));
      wave_->SetBoundsRect(bounds);
    }
    flash_timer_.Start(
        FROM_HERE, base::Milliseconds(16),
        base::BindRepeating(
            [](DownloadsButton* button) {
              const base::TimeDelta time =
                  base::TimeTicks::Now() - button->flash_start_;
              if (button->wave_) {
                if (time >= kWave) {
                  button->wave_->parent()->RemoveChildViewT(
                      button->wave_.get());
                  button->wave_ = nullptr;
                } else {
                  button->wave_->SchedulePaint();
                }
              }
              if (time >= kFlash) {
                button->flash_timer_.Stop();
              }
              button->SchedulePaint();
            },
            base::Unretained(this)));
  }
  // The panel shows it already.
  if (!panel_) {
    toast_delay_.Start(FROM_HERE, kToastDelay,
                       base::BindOnce(&DownloadsButton::ShowToast,
                                      base::Unretained(this), id));
  }
  SchedulePaint();
}

void DownloadsButton::ShowToast(uint32_t id) {
  download::DownloadItem* item = Find(id);
  if (!item || panel_) {
    return;
  }
  CloseToast();
  const bool failed =
      item->GetState() == download::DownloadItem::INTERRUPTED;
  DownloadToast::Content content{.name = NameOf(item),
                                 .extension = ExtensionOf(item),
                                 .file_color = FileColor(item),
                                 .failed = failed};
  if (failed) {
    content.meta = Tr(u"Interrompu");
  } else {
    // "2,4 Mo · Téléchargements" (the folder it is in).
    Profile* profile = controller_->profile();
    const base::FilePath folder = item->GetTargetFilePath().DirName();
    content.meta =
        FormatSize(item->GetTotalBytes() > 0 ? item->GetTotalBytes()
                                             : item->GetReceivedBytes()) +
        u" · " +
        (folder == DownloadPrefs::FromBrowserContext(profile)->DownloadPath()
             ? Tr(u"Téléchargements")
             : folder.BaseName().LossyDisplayName());
  }
  DownloadToast::Callbacks callbacks{
      .primary = base::BindRepeating(
          [](base::WeakPtr<DownloadsButton> button, uint32_t id) {
            download::DownloadItem* item = button ? button->Find(id) : nullptr;
            if (!item) {
              return;
            }
            if (item->GetState() == download::DownloadItem::INTERRUPTED) {
              item->Resume(/*user_resume=*/true);
            } else {
              item->OpenDownload();
            }
          },
          weak_factory_.GetWeakPtr(), id),
      .secondary = base::BindRepeating(
          [](base::WeakPtr<DownloadsButton> button, uint32_t id) {
            download::DownloadItem* item = button ? button->Find(id) : nullptr;
            if (!item) {
              return;
            }
            if (item->GetState() == download::DownloadItem::INTERRUPTED) {
              // After the card's closing (it is in its event).
              base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, base::BindOnce(&DownloadsButton::ShowPanel,
                                            button));
            } else {
              item->ShowDownloadInShell();
            }
          },
          weak_factory_.GetWeakPtr(), id),
      .closed = base::BindRepeating(&DownloadsButton::OnToastClosed,
                                    weak_factory_.GetWeakPtr(), id)};
  auto toast = std::make_unique<DownloadToast>(std::move(content),
                                               std::move(callbacks));
  toast_ = toast.get();
  auto frame = std::make_unique<PopoverFrame>(
      std::move(toast), DownloadToast::kRadius, gfx::Insets());
  PopoverFrame* frame_view = frame.get();
  const gfx::Size size = frame->CardSize(DownloadToast::kWidth);
  // 8 px from the bar's left, 4 px over it (the bar is 6 px over the
  // button).
  const gfx::Rect button = GetBoundsInScreen();
  toast_widget_ = ShowPopover(
      GetWidget(), std::move(frame),
      gfx::Rect(button.x(), button.y() - 6 - 4 - size.height(), size.width(),
                size.height()),
      /*activatable=*/false, "BroDownloadToast");
  // In: up 10 px from 97 %, from the button's side; or only a fade. (Its
  // own movement: longer, and the layer stays for the one out.)
  if (frame_view->layer()) {
    frame_view->layer()->GetAnimator()->AbortAllAnimations();
  }
  frame_view->SetPaintToLayer();
  frame_view->layer()->SetFillsBoundsOpaquely(false);
  frame_view->layer()->SetOpacity(0);
  const bool reduced = gfx::Animation::PrefersReducedMotion();
  if (!reduced) {
    const gfx::PointF origin(PopoverFrame::kShadowMargins.left() + 14,
                             PopoverFrame::kShadowMargins.top() +
                                 size.height());
    gfx::Transform from;
    from.Translate(origin.x(), origin.y() + 10);
    from.Scale(0.97f, 0.97f);
    from.Translate(-origin.x(), -origin.y());
    frame_view->layer()->SetTransform(from);
  }
  views::AnimationBuilder()
      .Once()
      .SetDuration(base::Milliseconds(reduced ? 150 : 320))
      .SetOpacity(frame_view, 1, gfx::Tween::EASE_OUT)
      .SetTransform(frame_view, gfx::Transform(),
                    gfx::Tween::FAST_OUT_SLOW_IN_3);
  SchedulePaint();
}

void DownloadsButton::OnToastClosed(uint32_t id, bool by_user) {
  // By hand: seen. By itself: the dot, and a click shows it again.
  if (by_user || !unseen_.contains(id)) {
    unseen_.erase(id);
    reshow_.reset();
  } else {
    reshow_ = id;
  }
  toast_ = nullptr;
  std::unique_ptr<views::Widget> widget = std::move(toast_widget_);
  if (widget) {
    // Out: a 150 ms fade, then gone (not from within its event).
    views::View* frame = widget->GetContentsView();
    if (frame && frame->layer()) {
      auto done = base::BindOnce(
          [](std::unique_ptr<views::Widget> widget) {
            base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
                FROM_HERE, std::move(widget));
          },
          std::move(widget));
      views::AnimationBuilder()
          .OnEnded(std::move(done))
          .Once()
          .SetDuration(base::Milliseconds(150))
          .SetOpacity(frame, 0, gfx::Tween::LINEAR);
    } else {
      base::SequencedTaskRunner::GetCurrentDefault()->DeleteSoon(
          FROM_HERE, std::move(widget));
    }
  }
  Changed();
}

void DownloadsButton::CloseToast() {
  toast_delay_.Stop();
  if (toast_) {
    toast_->Close(/*by_user=*/true);
  }
}

void DownloadsButton::ShowPanel() {
  if (panel_widget_) {
    ClosePanel();
    return;
  }
  if (base::TimeTicks::Now() - panel_closed_ < base::Milliseconds(300)) {
    return;  // This click closed it.
  }
  // A card closed by itself: shown again, seen now.
  if (reshow_ && unseen_.contains(*reshow_) && Find(*reshow_) && !toast_) {
    const uint32_t id = *reshow_;
    reshow_.reset();
    unseen_.erase(id);
    ShowToast(id);
    Changed();
    return;
  }
  CloseToast();
  reshow_.reset();
  // What was new is seen now (still tinted in this opening).
  std::set<uint32_t> fresh;
  fresh.swap(unseen_);
  auto panel = std::make_unique<Panel>(this, std::move(fresh));
  panel_ = panel.get();
  panel_->Update(Listed());
  auto frame = std::make_unique<PopoverFrame>(std::move(panel), kPanelRadius,
                                              gfx::Insets(kPanelPadding));
  panel_frame_ = frame.get();
  const gfx::Size size = frame->CardSize(kPanelWidth);
  const gfx::Rect button = GetBoundsInScreen();
  panel_widget_ = ShowPopover(
      GetWidget(), std::move(frame),
      gfx::Rect(button.x() - kPanelPadding, button.y() - 6 - size.height(),
                size.width(), size.height()),
      /*activatable=*/true, "BroDownloadsPanel");
  panel_widget_->AddObserver(this);
  Changed();
}

void DownloadsButton::PlacePanel() {
  if (!panel_widget_ || !panel_frame_) {
    return;
  }
  const gfx::Size size = panel_frame_->CardSize(kPanelWidth);
  const gfx::Rect button = GetBoundsInScreen();
  panel_widget_->SetBounds(PopoverWindowBounds(
      gfx::Rect(button.x() - kPanelPadding, button.y() - 6 - size.height(),
                size.width(), size.height())));
}

void DownloadsButton::ClosePanel() {
  if (!panel_widget_) {
    return;
  }
  panel_closed_ = base::TimeTicks::Now();
  panel_widget_->RemoveObserver(this);
  panel_ = nullptr;
  panel_frame_ = nullptr;
  motion::FadeOut(std::move(panel_widget_));
  SchedulePaint();
}

void DownloadsButton::OnWidgetActivationChanged(views::Widget* widget,
                                                bool active) {
  if (!active && widget == panel_widget_.get()) {
    ClosePanel();
  }
}

void DownloadsButton::OnWidgetDestroying(views::Widget* widget) {
  widget->RemoveObserver(this);
}

void DownloadsButton::ClearList() {
  // The files stay in their folder: only the list forgets them.
  controller_->profile()->GetPrefs()->SetTime(spaces::kDownloadsClearedPref,
                                              base::Time::Now());
}

void DownloadsButton::OpenFolder() {
  Profile* profile = controller_->profile();
  platform_util::OpenItem(
      profile, DownloadPrefs::FromBrowserContext(profile)->DownloadPath(),
      platform_util::OPEN_FOLDER, base::DoNothing());
  ClosePanel();
}

void DownloadsButton::OpenLibrary() {
  ClosePanel();
  if (toggle_library_ && !library_open_) {
    toggle_library_.Run();
  }
}

BEGIN_METADATA(DownloadsButton)
END_METADATA

}  // namespace bro
