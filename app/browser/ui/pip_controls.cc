#include "bro/browser/ui/pip_controls.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "base/containers/flat_map.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/screen_preview.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/web_contents.h"
#include "services/media_session/public/cpp/media_image_manager.h"
#include "services/media_session/public/cpp/media_metadata.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/label.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace bro {

namespace {

// docs/design/pip-video.png (the mockup's 400 × 225 window, 10 px padding)
// and pip-lecteur-audio.png (a 340 × 106 card).
constexpr int kPadding = 10;
constexpr int kTile = 28;
constexpr int kTileGap = 6;
constexpr int kPlaySize = 48;
constexpr int kNextSize = 36;
constexpr int kCenterGap = 16;
// The video's progress, with the other controls (on hover): a 4 px bar
// above the bottom row, from the left tile's edge to the right one's, 6 px
// under the mouse; its seek area taller, easier to click.
constexpr int kSeekBarHeight = 4;
constexpr int kSeekHoverHeight = 6;
constexpr int kSeekAreaHeight = 16;
constexpr int kSeekBarGap = 4;
// The same docked, over the smaller video: 3 px (5 under the mouse), 8 px
// from its sides and bottom.
constexpr int kDockSeekBarHeight = 3;
constexpr int kDockSeekHoverHeight = 5;
constexpr int kDockSeekInset = 8;

constexpr int kCardPadding = 12;
constexpr int kArtworkSize = 40;
constexpr int kCardPlaySize = 32;
constexpr SkColor kCardBackground = SkColorSetRGB(0x25, 0x26, 0x28);
constexpr SkColor kCardIcon = SkColorSetRGB(0xd4, 0xd4, 0xd4);
constexpr SkColor kCardSubtitle = SkColorSetRGB(0xac, 0xad, 0xae);
constexpr SkColor kCardTime = SkColorSetRGB(0xbd, 0xbd, 0xbe);

// The prototype's large video (docs/design/etape-2, its "flux vidéo · grand
// format"): a bar 24 px from the sides, 20 px from the bottom; times and
// progress, then 40 px buttons, 14 px apart; the shade under it rises
// 60 px above.
constexpr int kLargePadding = 24;
constexpr int kLargeBottom = 20;
constexpr int kLargeButton = 40;
constexpr int kLargeGap = 8;
constexpr int kLargeRowGap = 14;
constexpr int kLargeTimeRow = 18;
constexpr int kLargeShade =
    60 + kLargeTimeRow + kLargeRowGap + kLargeButton + kLargeBottom;
constexpr int kScreenButton = 34;

// Bro's screen numbers: left to right, then top to bottom (as "Envoyer vers
// l'écran N").
std::vector<display::Display> Screens() {
  std::vector<display::Display> screens =
      display::Screen::Get()->GetAllDisplays();
  std::ranges::sort(screens, [](const display::Display& a,
                                const display::Display& b) {
    return std::pair(a.bounds().x(), a.bounds().y()) <
           std::pair(b.bounds().x(), b.bounds().y());
  });
  return screens;
}

bool IsDarkTheme(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

SkColor White(float alpha) {
  return SkColorSetA(SK_ColorWHITE, static_cast<U8CPU>(alpha * 255));
}

gfx::FontList Font(int size, gfx::Font::Weight weight) {
  return gfx::FontList().DeriveWithSizeDelta(size - gfx::FontList().GetFontSize())
      .DeriveWithWeight(weight);
}

// "4:05", "1:02:03".
std::u16string FormatTime(base::TimeDelta time) {
  const int64_t seconds = std::max<int64_t>(0, time.InSeconds());
  const int64_t hours = seconds / 3600;
  const int64_t minutes = (seconds / 60) % 60;
  const auto two = [](int64_t n) {
    return base::StrCat(
        {n < 10 ? u"0" : u"", base::NumberToString16(n)});
  };
  if (hours > 0) {
    return base::StrCat({base::NumberToString16(hours), u":", two(minutes),
                         u":", two(seconds % 60)});
  }
  return base::StrCat(
      {base::NumberToString16(minutes), u":", two(seconds % 60)});
}

std::unique_ptr<views::Label> MakeLabel(const gfx::FontList& font,
                                        SkColor color,
                                        gfx::HorizontalAlignment align) {
  auto label = std::make_unique<views::Label>();
  label->SetFontList(font);
  label->SetEnabledColor(color);
  label->SetBackgroundColor(SK_ColorTRANSPARENT);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetHorizontalAlignment(align);
  label->SetElideBehavior(gfx::ELIDE_TAIL);
  label->SetCanProcessEventsWithinSubtree(false);
  return label;
}

void CenterVertically(views::View* view, int x, int center_y, int width) {
  const int height = view->GetPreferredSize().height();
  view->SetBounds(x, center_y - height / 2, std::max(0, width), height);
}

}  // namespace

// A control of the mockup: an icon (and, for "Retour à l'onglet", a text) on
// a translucent tile or disc.
class PipControls::Button : public views::Button {
  METADATA_HEADER(Button, views::Button)

 public:
  enum class Style {
    kTile,   // Rounded square, white at 16 % (26 % hovered).
    kRound,  // Disc, white at `alpha` (+10 % hovered).
    kPlain,  // Nothing until hovered.
    kSolid,  // White disc, dark icon (the audio player's play).
    kSquare,  // The large video's: radius 10, white at `alpha` (+12 %
              // hovered), or nothing until hovered (16 %) when 0.
    // Docked (SetDockColors): a disc of `fill`; nothing until hovered
    // (`fill`, radius 6); the corner's 20 px discs, the popover's material.
    kDockSolid,
    kDockPlain,
    kDockMini,
    kArea,  // Nothing at all: a clickable area over labels.
  };

  Button(PressedCallback callback,
         Icon icon,
         std::u16string name,
         Style style,
         int icon_size,
         SkColor icon_color = SK_ColorWHITE,
         float alpha = 0.16f)
      : views::Button(std::move(callback)),
        icon_(icon),
        style_(style),
        icon_size_(icon_size),
        icon_color_(icon_color),
        alpha_(alpha) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }

  void SetIcon(Icon icon, std::u16string name) {
    icon_ = icon;
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SchedulePaint();
  }

  void SetLook(Style style, SkColor icon_color) {
    style_ = style;
    icon_color_ = icon_color;
    SchedulePaint();
  }

  void SetDockColors(SkColor fill, SkColor icon) {
    fill_ = fill;
    icon_color_ = icon;
    SchedulePaint();
  }

  // The pointer comes on it (true) or leaves it: the full screen button's
  // screen preview.
  void SetHoverCallback(base::RepeatingCallback<void(bool)> on_hover) {
    on_hover_ = std::move(on_hover);
  }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    if (on_hover_) {
      on_hover_.Run(true);
    }
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    if (on_hover_) {
      on_hover_.Run(false);
    }
  }

  void SetText(std::u16string text) {
    text_ = std::move(text);
    PreferredSizeChanged();
  }

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    if (text_.empty()) {
      return gfx::Size(kTile, kTile);
    }
    return gfx::Size(8 + 14 + 6 + gfx::GetStringWidth(text_, TextFont()) + 10,
                     kTile);
  }

  void StateChanged(ButtonState old_state) override { SchedulePaint(); }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    switch (style_) {
      case Style::kTile:
        flags.setColor(White(hot ? alpha_ + 0.1f : alpha_));
        canvas->DrawRoundRect(bounds, 7, flags);
        break;
      case Style::kRound:
        flags.setColor(White(hot ? alpha_ + 0.1f : alpha_));
        canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2, flags);
        break;
      case Style::kPlain:
        if (hot && GetEnabled()) {
          flags.setColor(White(0.14f));
          canvas->DrawRoundRect(bounds, 7, flags);
        }
        break;
      case Style::kSolid:
        flags.setColor(hot ? SkColorSetRGB(0xe6, 0xe6, 0xe6) : SK_ColorWHITE);
        canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2, flags);
        break;
      case Style::kSquare:
        if (alpha_ > 0 || (hot && GetEnabled())) {
          flags.setColor(White(alpha_ > 0 ? (hot ? alpha_ + 0.12f : alpha_)
                                          : 0.16f));
          canvas->DrawRoundRect(bounds, 10, flags);
        }
        break;
      case Style::kDockSolid:
        flags.setColor(fill_);
        canvas->DrawCircle(bounds.CenterPoint(),
                           bounds.width() / 2 * (GetState() == STATE_PRESSED
                                                     ? 0.92f
                                                     : 1.0f),
                           flags);
        break;
      case Style::kDockPlain:
        if (hot && GetEnabled()) {
          flags.setColor(fill_);
          canvas->DrawRoundRect(bounds, 6, flags);
        }
        break;
      case Style::kDockMini: {
        // var(--pop) and var(--popsh): a hairline and a soft shadow.
        flags.setColor(SkColorSetARGB(0x24, 0, 0, 0));
        canvas->DrawCircle(bounds.CenterPoint() + gfx::Vector2dF(0, 1),
                           bounds.width() / 2, flags);
        flags.setColor(SkColorSetARGB(0x30, 0, 0, 0));
        canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2 - 0.5f,
                           flags);
        flags.setColor(hot ? color_utils::AlphaBlend(SK_ColorBLACK, fill_, 0.05f)
                           : fill_);
        canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2 - 1,
                           flags);
        break;
      }
      case Style::kArea:
        return;
    }
    SkColor color = style_ == Style::kSolid ? kCardBackground : icon_color_;
    if (!GetEnabled()) {
      color = SkColorSetA(color, 0x60);
    }
    if (text_.empty()) {
      PaintIcon(canvas, icon_,
                gfx::RectF((bounds.width() - icon_size_) / 2,
                           (bounds.height() - icon_size_) / 2, icon_size_,
                           icon_size_),
                color);
      return;
    }
    PaintIcon(canvas, icon_, gfx::RectF(8, (bounds.height() - 14) / 2, 14, 14),
              color);
    canvas->DrawStringRect(text_, TextFont(), color,
                           gfx::Rect(8 + 14 + 6, 0, width() - 28 - 10,
                                     height()));
  }

 private:
  static gfx::FontList TextFont() {
    return Font(12, gfx::Font::Weight::MEDIUM);
  }

  Icon icon_;
  Style style_;
  int icon_size_;
  SkColor icon_color_;
  float alpha_;
  SkColor fill_ = SK_ColorTRANSPARENT;
  std::u16string text_;
  base::RepeatingCallback<void(bool)> on_hover_;
};

BEGIN_METADATA(PipControls, Button)
END_METADATA

// The progress: white over a translucent track. A click or a drag seeks.
class PipControls::Progress : public views::View {
  METADATA_HEADER(Progress, views::View)

 public:
  // `hover_height`: the bar's, under the mouse (0: unchanged).
  Progress(base::RepeatingCallback<void(double)> seek,
           int bar_height,
           float track_alpha,
           int hover_height = 0)
      : seek_(std::move(seek)),
        bar_height_(bar_height),
        track_alpha_(track_alpha),
        hover_height_(hover_height) {}

  // Docked: its colors, a knob at the position (the audio player's), and
  // the bar along the bottom edge (the video's).
  void SetDockLook(SkColor track, SkColor done, bool knob, bool bottom) {
    dock_look_ = true;
    track_ = track;
    done_ = done;
    knob_ = knob;
    bottom_ = bottom;
    SchedulePaint();
  }

  void SetFraction(double fraction, bool seekable) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    seekable_ = seekable;
    // The playing position doesn't take the knob back from the pointer.
    if (dragging_) {
      return;
    }
    if (fraction != fraction_) {
      fraction_ = fraction;
      SchedulePaint();
    }
  }

  // views::View:
  void OnMouseEntered(const ui::MouseEvent& event) override {
    hovered_ = true;
    SchedulePaint();
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    hovered_ = false;
    SchedulePaint();
  }
  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    return seek_ && seekable_ ? ui::Cursor(ui::mojom::CursorType::kHand)
                              : ui::Cursor();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (dock_look_) {
      PaintDocked(canvas);
      return;
    }
    const int bar_height = BarHeight();
    const gfx::RectF bar(0, (height() - bar_height) / 2.0f, width(),
                         bar_height);
    const float radius = bar_height / 2.0f;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(White(track_alpha_));
    canvas->DrawRoundRect(bar, radius, flags);
    gfx::RectF done = bar;
    done.set_width(bar.width() * fraction_);
    flags.setColor(SK_ColorWHITE);
    canvas->DrawRoundRect(done, radius, flags);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (!seek_ || !seekable_ || width() <= 0) {
      return false;
    }
    dragging_ = true;
    Follow(event.x());
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    Follow(event.x());
    return true;
  }

  // Released, the media goes there: once (a page seeking at every step of
  // the drag stalls), the knob following the pointer meanwhile.
  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!dragging_) {
      return;
    }
    Follow(event.x());
    dragging_ = false;
    seek_.Run(fraction_);
    SchedulePaint();
  }

  void OnMouseCaptureLost() override {
    if (dragging_) {
      dragging_ = false;
      seek_.Run(fraction_);
    }
  }

 private:
  // With a knob, the bar stands its radius in from the ends: the knob at 0
  // or at the end stays whole.
  int Inset() const { return dock_look_ && knob_ ? kKnobRadius : 0; }

  int BarHeight() const {
    return (hovered_ || dragging_) && seekable_ && hover_height_
               ? hover_height_
               : bar_height_;
  }

  void PaintDocked(gfx::Canvas* canvas) {
    const int bar_height = BarHeight();
    const gfx::RectF bar(
        Inset(),
        bottom_ ? height() - bar_height : (height() - bar_height) / 2.0f,
        std::max(0, width() - 2 * Inset()), bar_height);
    const float radius = bottom_ ? 0 : bar_height / 2.0f;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(track_);
    canvas->DrawRoundRect(bar, radius, flags);
    gfx::RectF done = bar;
    done.set_width(bar.width() * fraction_);
    flags.setColor(done_);
    canvas->DrawRoundRect(done, radius, flags);
    if (knob_ && seekable_) {
      // 9 px, white, a hairline and a shadow.
      const gfx::PointF center(done.right(), bar.CenterPoint().y());
      flags.setColor(SkColorSetARGB(0x30, 0, 0, 0));
      canvas->DrawCircle(center + gfx::Vector2dF(0, 0.75f), 5, flags);
      flags.setColor(SkColorSetARGB(0x33, 0, 0, 0));
      canvas->DrawCircle(center, 5, flags);
      flags.setColor(SK_ColorWHITE);
      canvas->DrawCircle(center, 4.5f, flags);
    }
  }

  // The knob under the pointer.
  void Follow(int x) {
    const int width = std::max(1, this->width() - 2 * Inset());
    const double fraction =
        std::clamp((x - Inset()) / double(width), 0.0, 1.0);
    if (fraction != fraction_) {
      fraction_ = fraction;
      SchedulePaint();
    }
  }

  base::RepeatingCallback<void(double)> seek_;
  int bar_height_;
  float track_alpha_;
  int hover_height_;
  bool seekable_ = false;
  bool hovered_ = false;
  bool dragging_ = false;
  double fraction_ = 0;
  bool dock_look_ = false;
  SkColor track_ = SK_ColorTRANSPARENT;
  SkColor done_ = SK_ColorWHITE;
  bool knob_ = false;
  bool bottom_ = false;
  static constexpr int kKnobRadius = 5;
};

BEGIN_METADATA(PipControls, Progress)
END_METADATA

namespace {

// The audio player's cover in `size`, rounded by 6: the page's artwork, or
// stripes and a speaker.
void PaintCover(gfx::Canvas* canvas,
                const gfx::Size& size,
                const gfx::ImageSkia& image) {
  const int width = size.width();
  const int height = size.height();
  const SkRect rect = SkRect::MakeWH(width, height);
  gfx::ScopedCanvas scoped(canvas);
  canvas->ClipPath(SkPath::RRect(SkRRect::MakeRectXY(rect, 6, 6)), true);
  if (!image.isNull()) {
    // Covers the square, centered.
    const float scale = std::max(width / float(image.width()),
                                 height / float(image.height()));
    const int w = image.width() * scale;
    const int h = image.height() * scale;
    canvas->DrawImageInt(image, 0, 0, image.width(), image.height(),
                         (width - w) / 2, (height - h) / 2, w, h, true);
    return;
  }
  canvas->DrawColor(SkColorSetRGB(0x2a, 0x2b, 0x2d));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetRGB(0x34, 0x35, 0x37));
  for (int x = -height; x < width + height; x += 14) {
    SkPathBuilder stripe;
    stripe.moveTo(x, 0);
    stripe.lineTo(x + 7, 0);
    stripe.lineTo(x + 7 - height, height);
    stripe.lineTo(x - height, height);
    stripe.close();
    canvas->DrawPath(stripe.detach(), flags);
  }
  PaintIcon(canvas, Icon::kAudio,
            gfx::RectF((width - 14) / 2.0f, (height - 14) / 2.0f, 14, 14),
            SkColorSetRGB(0xb4, 0xb4, 0xb6));
}

}  // namespace

// The audio player's cover.
class PipControls::Artwork : public views::View {
  METADATA_HEADER(Artwork, views::View)

 public:
  Artwork() { SetCanProcessEventsWithinSubtree(false); }

  void SetImage(const gfx::ImageSkia& image) {
    image_ = image;
    SchedulePaint();
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    PaintCover(canvas, size(), image_);
  }

 private:
  gfx::ImageSkia image_;
};

BEGIN_METADATA(PipControls, Artwork)
END_METADATA

// Follows the page's media session for its title, artist and artwork.
class PipControls::Observer
    : public media_session::mojom::MediaSessionObserver {
 public:
  Observer(content::WebContents* contents, PipControls* owner)
      : owner_(owner) {
    if (content::MediaSession* session = content::MediaSession::Get(contents)) {
      session->AddObserver(receiver_.BindNewPipeAndPassRemote());
    }
  }

  // media_session::mojom::MediaSessionObserver:
  void MediaSessionInfoChanged(
      media_session::mojom::MediaSessionInfoPtr info) override {}
  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata) override {
    owner_->OnMetadata(metadata ? metadata->title : std::u16string(),
                       metadata ? metadata->artist : std::u16string());
  }
  void MediaSessionActionsChanged(
      const std::vector<media_session::mojom::MediaSessionAction>& actions)
      override {}
  void MediaSessionImagesChanged(
      const base::flat_map<media_session::mojom::MediaSessionImageType,
                           std::vector<media_session::MediaImage>>& images)
      override {
    const auto it =
        images.find(media_session::mojom::MediaSessionImageType::kArtwork);
    owner_->OnArtworkImages(it == images.end()
                                ? std::vector<media_session::MediaImage>()
                                : it->second);
  }
  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& position) override {}

 private:
  raw_ptr<PipControls> owner_;
  mojo::Receiver<media_session::mojom::MediaSessionObserver> receiver_{this};
};

namespace {

// A screen of the large video's segment: its number, 34 px, white with dark
// text when it is the current one.
class ScreenNumber : public views::Button {
  METADATA_HEADER(ScreenNumber, views::Button)

 public:
  ScreenNumber(PressedCallback callback, std::u16string number, bool current)
      : views::Button(std::move(callback)),
        number_(std::move(number)),
        current_(current) {
    const std::u16string name = Tr(u"Afficher sur l’écran $1", {number_});
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }
  void StateChanged(ButtonState old_state) override { SchedulePaint(); }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool hot =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (current_ || hot) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(current_ ? SK_ColorWHITE : White(0.22f));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    }
    canvas->DrawStringRectWithFlags(
        number_, Font(13, gfx::Font::Weight::SEMIBOLD),
        current_ ? SK_ColorBLACK : SK_ColorWHITE, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  std::u16string number_;
  bool current_;
};

BEGIN_METADATA(ScreenNumber)
END_METADATA

}  // namespace

// The large video's screens: a segment of 34 px numbers, the current one
// white with dark text.
class PipControls::ScreenSwitch : public views::View {
  METADATA_HEADER(ScreenSwitch, views::View)

 public:
  explicit ScreenSwitch(base::RepeatingCallback<void(int64_t)> pick)
      : pick_(std::move(pick)) {}

  void Set(const std::vector<display::Display>& screens, int64_t current) {
    RemoveAllChildViews();
    for (size_t i = 0; i < screens.size(); ++i) {
      const int64_t id = screens[i].id();
      const std::u16string number = base::NumberToString16(i + 1);
      AddChildView(std::make_unique<ScreenNumber>(
          base::BindRepeating(pick_, id), number, id == current));
    }
    PreferredSizeChanged();
  }

  // padding 3, 2 apart.
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    const int n = static_cast<int>(children().size());
    return gfx::Size(n ? 6 + n * kScreenButton + (n - 1) * 2 : 0,
                     kScreenButton + 6);
  }

  void Layout(PassKey) override {
    int x = 3;
    for (views::View* child : children()) {
      child->SetBounds(x, 3, kScreenButton, kScreenButton);
      x += kScreenButton + 2;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(White(0.12f));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 10, flags);
  }

 private:
  base::RepeatingCallback<void(int64_t)> pick_;
};

BEGIN_METADATA(PipControls, ScreenSwitch)
END_METADATA

namespace {

// A screen of the menu: monitor icon, its name, the full screen icon; the
// whole row puts the video full screen there (only full screen: no large
// window). Hovered, the selection's tint, and that screen glows
// (screen_preview.h). Padding 0 8px.
class ScreenMenuRow : public views::Button {
  METADATA_HEADER(ScreenMenuRow, views::Button)

 public:
  ScreenMenuRow(std::u16string label,
                int64_t id,
                base::RepeatingCallback<void(int64_t, bool)> show_on)
      : views::Button(base::BindRepeating(
            [](base::RepeatingCallback<void(int64_t, bool)> show_on,
               int64_t id) {
              HideScreenPreview();
              show_on.Run(id, true);
            },
            show_on, id)),
        label_(std::move(label)),
        id_(id) {
    const std::u16string name = Tr(u"Plein écran sur $1", {label_});
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::Button::OnMouseEntered(event);
    ShowScreenPreview(GetWidget(), id_);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    views::Button::OnMouseExited(event);
    HideScreenPreview();
  }
  void StateChanged(ButtonState old_state) override { SchedulePaint(); }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hot) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF)
                          : SkColorSetARGB(0x14, 0, 0, 0));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 7, flags);
    }
    const SkColor text = dark ? SkColorSetRGB(0xED, 0xEE, 0xF0)
                              : SkColorSetRGB(0x19, 0x1B, 0x1D);
    const SkColor icon = dark ? SkColorSetRGB(0xAF, 0xB1, 0xB5)
                              : SkColorSetRGB(0x50, 0x53, 0x57);
    PaintIcon(canvas, Icon::kMonitor, gfx::RectF(8, 10.5f, 15, 15), icon);
    PaintIcon(canvas, Icon::kFullscreen,
              gfx::RectF(width() - 8 - 15, 10.5f, 15, 15), hot ? text : icon);
    canvas->DrawStringRect(
        label_, gfx::FontList(), text,
        gfx::Rect(8 + 16 + 10, 0, std::max(0, width() - 34 - 8 - 15 - 8),
                  height()));
  }

 private:
  std::u16string label_;
  const int64_t id_;
};

BEGIN_METADATA(ScreenMenuRow)
END_METADATA

// The menu's contents (its material: PopoverFrame, radius 12): padding 6,
// the "Afficher la vidéo sur" header, a row per screen; 240 px wide (300 in
// the prototype, whose choices were words).
class ScreenMenuView : public views::View {
  METADATA_HEADER(ScreenMenuView, views::View)

 public:
  ScreenMenuView(base::RepeatingCallback<void(int64_t, bool)> show_on,
                 int64_t current) {
    const std::vector<display::Display> screens = Screens();
    for (size_t i = 0; i < screens.size(); ++i) {
      std::u16string label =
          Tr(screens[i].id() == current ? u"Écran $1 · ici" : u"Écran $1",
             {base::NumberToString16(i + 1)});
      AddChildView(std::make_unique<ScreenMenuRow>(std::move(label),
                                                   screens[i].id(), show_on));
    }
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(220, 6 + 26 + 36 * children().size() + 6);
  }

  void Layout(PassKey) override {
    int y = 6 + 26;
    for (views::View* child : children()) {
      child->SetBounds(6, y, width() - 12, 36);
      y += 36;
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    // padding 6px 8px, 11 px semibold, tertiary.
    canvas->DrawStringRect(
        Tr(u"Plein écran sur"), Font(11, gfx::Font::Weight::SEMIBOLD),
        dark ? SkColorSetRGB(0x8E, 0x90, 0x95)
             : SkColorSetRGB(0x69, 0x6C, 0x71),
        gfx::Rect(6 + 8, 6, width() - 28, 26));
  }
};

BEGIN_METADATA(ScreenMenuView)
END_METADATA

}  // namespace

// "Afficher la vidéo sur": the prototype's menu of "Agrandir", 8 px above
// the window, its right edge on the window's. Closes when it loses the
// focus.
class PipControls::ScreenMenu : public views::WidgetObserver {
 public:
  ScreenMenu(PipControls* owner, int64_t current) : owner_(owner) {
    views::Widget* parent = owner->GetWidget();
    auto frame = std::make_unique<PopoverFrame>(
        std::make_unique<ScreenMenuView>(owner->actions_.show_on, current), 12,
        gfx::Insets());
    const gfx::Size size = frame->CardSize();
    const gfx::Rect window = parent->GetWindowBoundsInScreen();
    const gfx::Rect area =
        display::Screen::Get()->GetDisplayMatching(window).work_area();
    gfx::Rect bounds(window.right() - size.width(),
                     window.y() - 8 - size.height(), size.width(),
                     size.height());
    if (bounds.y() < area.y()) {
      bounds.set_y(window.bottom() + 8);  // No room above: below.
    }
    bounds.AdjustToFit(area);
    widget_ = ShowPopover(parent, std::move(frame), bounds,
                          /*activatable=*/true, "BroPipScreenMenu");
    observation_.Observe(widget_.get());
  }

  ~ScreenMenu() override {
    HideScreenPreview();
    observation_.Reset();
    motion::FadeOut(std::move(widget_));
  }

  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (!active) {
      owner_->CloseScreenMenuSoon();
    }
  }

 private:
  raw_ptr<PipControls> owner_;
  std::unique_ptr<views::Widget> widget_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

namespace {

// The docked audio player's cover (32 px): a click shows the video, which
// its hover says.
class DockThumb : public views::Button {
  METADATA_HEADER(DockThumb, views::Button)

 public:
  explicit DockThumb(PressedCallback callback)
      : views::Button(std::move(callback)) {
    SetTooltipText(Tr(u"Afficher la vidéo"));
    GetViewAccessibility().SetName(Tr(u"Afficher la vidéo"));
  }

  void SetImage(const gfx::ImageSkia& image) {
    image_ = image;
    SchedulePaint();
  }

  // The pointer on the card: the cover already says it shows the video
  // (lighter than on the cover itself).
  void SetCardHovered(bool hovered) {
    card_hovered_ = hovered;
    SchedulePaint();
  }

  void StateChanged(ButtonState old_state) override { SchedulePaint(); }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    PaintCover(canvas, size(), image_);
    const bool hot =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hot || card_hovered_) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(SkColorSetARGB(hot ? 0x73 : 0x47, 0, 0, 0));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
      PaintIcon(canvas, Icon::kVideo,
                gfx::RectF((width() - 16) / 2.0f, (height() - 16) / 2.0f, 16,
                           16),
                SK_ColorWHITE);
    }
  }

 private:
  gfx::ImageSkia image_;
  bool card_hovered_ = false;
};

BEGIN_METADATA(DockThumb)
END_METADATA

}  // namespace

// Docked (the prototype's "Teinte et lecteur intégré", 1d and 1e), in the
// sidebar's colors over the card it draws: the audio player's two rows —
// cover, title and artist, play, next, back to the page; times and progress
// — with PiP and close on its corner while hovered; or the video, its
// controls and progress over it while hovered or paused, and its title and
// time under it.
class PipControls::DockView : public views::View {
  METADATA_HEADER(DockView, views::View)

 public:
  explicit DockView(PipControls* owner) : owner_(owner) {
    using Style = Button::Style;
    const Actions& actions = owner->actions_;
    const auto bind = [](const base::RepeatingClosure& closure) {
      return views::Button::PressedCallback(closure);
    };
    // The audio player.
    thumb_ = AddChildView(std::make_unique<DockThumb>(
        base::BindRepeating(actions.audio_mode, false)));
    title_ = AddChildView(MakeLabel(Font(12, gfx::Font::Weight::SEMIBOLD),
                                    SK_ColorBLACK, gfx::ALIGN_LEFT));
    subtitle_ = AddChildView(MakeLabel(Font(11, gfx::Font::Weight::NORMAL),
                                       SK_ColorBLACK, gfx::ALIGN_LEFT));
    text_area_ = AddChildView(std::make_unique<Button>(
        bind(actions.back_to_tab), Icon::kToTab, Tr(u"Revenir à l’onglet"),
        Style::kArea, 0));
    play_ = AddChildView(std::make_unique<Button>(
        bind(actions.play_pause), Icon::kPlay, Tr(u"Lecture / pause"),
        Style::kDockSolid, 12));
    next_ = AddChildView(std::make_unique<Button>(
        bind(actions.next_track), Icon::kNext, Tr(u"Suivant"),
        Style::kDockPlain, 13));
    expand_ = AddChildView(std::make_unique<Button>(
        bind(actions.back_to_tab), Icon::kExpand, Tr(u"Agrandir la vidéo"),
        Style::kDockPlain, 13));
    elapsed_ = AddChildView(MakeLabel(Font(10, gfx::Font::Weight::NORMAL),
                                      SK_ColorBLACK, gfx::ALIGN_LEFT));
    elapsed_->SetElideBehavior(gfx::NO_ELIDE);
    duration_ = AddChildView(MakeLabel(Font(10, gfx::Font::Weight::NORMAL),
                                       SK_ColorBLACK, gfx::ALIGN_RIGHT));
    duration_->SetElideBehavior(gfx::NO_ELIDE);
    progress_ = AddChildView(
        std::make_unique<Progress>(actions.seek, 3, 0));
    undock_ = AddChildView(std::make_unique<Button>(
        base::BindRepeating(actions.dock, false), Icon::kPip,
        Tr(u"Picture-in-Picture"), Style::kDockMini, 11));
    close_ = AddChildView(std::make_unique<Button>(
        bind(actions.close), Icon::kX, Tr(u"Fermer"), Style::kDockMini, 9));

    // The video.
    video_audio_ = AddChildView(std::make_unique<Button>(
        base::BindRepeating(actions.audio_mode, true), Icon::kAudio,
        Tr(u"Audio seul"), Style::kPlain, 13));
    video_undock_ = AddChildView(std::make_unique<Button>(
        base::BindRepeating(actions.dock, false), Icon::kPip,
        Tr(u"Picture-in-Picture"), Style::kPlain, 13));
    video_expand_ = AddChildView(std::make_unique<Button>(
        bind(actions.back_to_tab), Icon::kExpand, Tr(u"Agrandir la vidéo"),
        Style::kPlain, 13));
    video_close_ = AddChildView(std::make_unique<Button>(
        bind(actions.close), Icon::kX, Tr(u"Fermer"), Style::kPlain, 11));
    video_play_ = AddChildView(std::make_unique<Button>(
        bind(actions.play_pause), Icon::kPlay, Tr(u"Lecture / pause"),
        Style::kRound, 14, SK_ColorWHITE, 0.22f));
    video_next_ = AddChildView(std::make_unique<Button>(
        bind(actions.next_track), Icon::kNext, Tr(u"Suivant"), Style::kRound,
        12, SK_ColorWHITE, 0.14f));
    video_seek_ = AddChildView(std::make_unique<Progress>(
        actions.seek, kDockSeekBarHeight, 0, kDockSeekHoverHeight));
    video_title_ = AddChildView(MakeLabel(
        Font(12, gfx::Font::Weight::SEMIBOLD), SK_ColorBLACK, gfx::ALIGN_LEFT));
    video_title_area_ = AddChildView(std::make_unique<Button>(
        bind(actions.back_to_tab), Icon::kToTab, Tr(u"Revenir à l’onglet"),
        Style::kArea, 0));
    video_time_ = AddChildView(MakeLabel(Font(10, gfx::Font::Weight::NORMAL),
                                         SK_ColorBLACK, gfx::ALIGN_RIGHT));
    video_time_->SetElideBehavior(gfx::NO_ELIDE);
    SetColors(false, SK_ColorBLUE);
  }

  void SetColors(bool dark, SkColor accent) {
    const SkColor fg = dark ? tokens::kTextDark : tokens::kTextLight;
    const SkColor fg2 =
        dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
    const SkColor fg3 =
        dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
    const SkColor hover = dark ? tokens::kHoverDark : tokens::kHoverLight;
    for (views::Label* label : {title_.get(), video_title_.get()}) {
      label->SetEnabledColor(fg);
    }
    subtitle_->SetEnabledColor(fg2);
    for (views::Label* label :
         {elapsed_.get(), duration_.get(), video_time_.get()}) {
      label->SetEnabledColor(fg3);
    }
    // background: var(--fg); color: var(--card).
    play_->SetDockColors(fg, dark ? SkColorSetRGB(0x1F, 0x20, 0x23)
                                  : SK_ColorWHITE);
    next_->SetDockColors(hover, fg2);
    expand_->SetDockColors(hover, fg2);
    const SkColor pop = dark ? SkColorSetRGB(0x26, 0x27, 0x2A)
                             : SkColorSetRGB(0xF9, 0xFA, 0xFB);
    undock_->SetDockColors(pop, fg2);
    close_->SetDockColors(pop, fg2);
    // color-mix(in oklch, var(--fg) 14%, transparent), the accent.
    progress_->SetDockLook(SkColorSetA(fg, 0x24), accent, /*knob=*/true,
                           /*bottom=*/false);
    video_seek_->SetDockLook(White(0.3f), accent, /*knob=*/false,
                             /*bottom=*/false);
    SchedulePaint();
  }

  void SetHovered(bool hovered) {
    if (hovered_ != hovered) {
      hovered_ = hovered;
      thumb_->SetCardHovered(hovered);
      UpdateVisibility();
    }
  }

  void SetTexts(const std::u16string& title, const std::u16string& subtitle) {
    title_->SetText(title);
    video_title_->SetText(title);
    subtitle_->SetText(subtitle);
  }

  void SetPlaying(bool playing) {
    playing_ = playing;
    const Icon icon = playing ? Icon::kPause : Icon::kPlay;
    const std::u16string name = playing ? Tr(u"Pause") : Tr(u"Lecture");
    play_->SetIcon(icon, name);
    video_play_->SetIcon(icon, name);
    UpdateVisibility();
  }

  void SetHasNext(bool has_next) {
    next_->SetEnabled(has_next);
    video_next_->SetEnabled(has_next);
  }

  void SetTime(const std::u16string& elapsed,
               const std::u16string& total,
               double fraction,
               bool known) {
    progress_->SetFraction(fraction, known);
    video_seek_->SetFraction(fraction, known);
    if (elapsed_->GetText() != elapsed || duration_->GetText() != total) {
      elapsed_->SetText(elapsed);
      duration_->SetText(total);
      video_time_->SetText(elapsed);
      InvalidateLayout();
    }
  }

  void SetArtwork(const gfx::ImageSkia& image) { thumb_->SetImage(image); }

  void UpdateVisibility() {
    const bool audio = owner_->audio_mode_;
    for (views::View* view : std::initializer_list<views::View*>{
             thumb_, title_, subtitle_, text_area_, play_, next_, expand_,
             elapsed_, duration_, progress_}) {
      view->SetVisible(audio);
    }
    // The corner's buttons, while hovered (the window then holds them).
    undock_->SetVisible(audio && owner_->dock_extended_);
    close_->SetVisible(audio && owner_->dock_extended_);
    const bool overlay = !audio && (hovered_ || !playing_);
    for (views::View* view : std::initializer_list<views::View*>{
             video_audio_, video_undock_, video_expand_, video_close_,
             video_play_, video_next_, video_seek_}) {
      view->SetVisible(overlay);
    }
    for (views::View* view : std::initializer_list<views::View*>{
             video_title_, video_title_area_, video_time_}) {
      view->SetVisible(!audio);
    }
    InvalidateLayout();
    SchedulePaint();
  }

  // The card, in this view: all of it, but for the corner's outset.
  gfx::Rect Card() const {
    gfx::Rect card(size());
    if (owner_->dock_extended_ && owner_->audio_mode_) {
      card.Inset(gfx::Insets::TLBR(kDockOutsetTop, 0, 0, kDockOutsetRight));
    }
    return card;
  }

  // padding 6px, 16:9, radius 7.
  gfx::Rect Video() const { return DockVideoBounds(size()); }

  // views::View:
  void Layout(PassKey) override {
    const gfx::Rect card = Card();
    if (owner_->audio_mode_) {
      LayoutAudio(card);
    } else {
      LayoutVideo();
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (owner_->audio_mode_ || !(hovered_ || !playing_)) {
      return;
    }
    // linear-gradient(oklch(0 0 0 / 0.4), oklch(0 0 0 / 0.12) 45%,
    // oklch(0 0 0 / 0.45)) over the video.
    const gfx::Rect video = Video();
    const SkPoint points[] = {SkPoint::Make(0, video.y()),
                              SkPoint::Make(0, video.bottom())};
    const SkColor4f colors[] = {
        SkColor4f::FromColor(SkColorSetARGB(0x66, 0, 0, 0)),
        SkColor4f::FromColor(SkColorSetARGB(0x1F, 0, 0, 0)),
        SkColor4f::FromColor(SkColorSetARGB(0x73, 0, 0, 0))};
    const SkScalar positions[] = {0, 0.45f, 1};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, positions, 3, SkTileMode::kClamp));
    canvas->DrawRoundRect(gfx::RectF(video), 7, flags);
  }

 private:
  void LayoutAudio(const gfx::Rect& card) {
    // The first row: 32 px, 8 apart.
    const int x = card.x() + 8;
    const int y = card.y() + 8;
    thumb_->SetBounds(x, y, 32, 32);
    expand_->SetBounds(card.right() - 8 - 24, y + 4, 24, 24);
    next_->SetBounds(expand_->x() - 8 - 24, y + 4, 24, 24);
    play_->SetBounds(next_->x() - 8 - 26, y + 3, 26, 26);
    const int text_x = thumb_->bounds().right() + 8;
    const int text_width = std::max(0, play_->x() - 8 - text_x);
    title_->SetBounds(text_x, y + 1, text_width, 16);
    subtitle_->SetBounds(text_x, y + 17, text_width, 15);
    text_area_->SetBounds(text_x, y, text_width, 32);

    // The second row: 16 px, its times at least 30 wide, 7 from the bar.
    const int row_y = y + 32 + 4;
    const int elapsed_width =
        std::max(30, elapsed_->GetPreferredSize().width());
    const int duration_width =
        std::max(30, duration_->GetPreferredSize().width());
    elapsed_->SetBounds(x, row_y, elapsed_width, 16);
    duration_->SetBounds(card.right() - 8 - duration_width, row_y,
                         duration_width, 16);
    // The bar 7 from the times; its area takes the knob's radius beyond.
    const int bar_x = elapsed_->bounds().right() + 7;
    progress_->SetBounds(bar_x - 5, row_y,
                         std::max(0, duration_->x() - 7 - bar_x) + 10, 16);

    // top: -7px; right: -5px; 4 apart.
    close_->SetBounds(card.right() + 5 - 20, card.y() - 7, 20, 20);
    undock_->SetBounds(close_->x() - 4 - 20, card.y() - 7, 20, 20);
  }

  void LayoutVideo() {
    const gfx::Rect video = Video();
    // Top right, padding 5, 2 apart.
    int right = video.right() - 5;
    for (views::View* button : std::initializer_list<views::View*>{
             video_close_, video_expand_, video_undock_, video_audio_}) {
      button->SetBounds(right - 24, video.y() + 5, 24, 24);
      right -= 24 + 2;
    }
    // Play and next in the middle, 14 apart, a little high.
    const gfx::Point center = video.CenterPoint();
    video_play_->SetBounds(center.x() - (34 + 14 + 28) / 2, center.y() - 3 - 17,
                           34, 34);
    video_next_->SetBounds(video_play_->bounds().right() + 14,
                           center.y() - 3 - 14, 28, 28);
    // The progress, with the controls: inset from the video's edges.
    const int bar_center =
        video.bottom() - kDockSeekInset - kDockSeekBarHeight / 2;
    video_seek_->SetBounds(video.x() + kDockSeekInset, bar_center - 6,
                           std::max(0, video.width() - 2 * kDockSeekInset),
                           12);
    // The title, 7 under the video, padding 0 2px.
    const int row_y = video.bottom() + 7;
    const int time_width = video_time_->GetPreferredSize().width();
    video_time_->SetBounds(video.right() - 2 - time_width, row_y, time_width,
                           16);
    const int title_x = video.x() + 2;
    const int title_width = std::max(0, video_time_->x() - 8 - title_x);
    video_title_->SetBounds(title_x, row_y, title_width, 16);
    video_title_area_->SetBounds(title_x, row_y, title_width, 16);
  }

  const raw_ptr<PipControls> owner_;
  bool hovered_ = false;
  bool playing_ = false;

  raw_ptr<DockThumb> thumb_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> subtitle_ = nullptr;
  raw_ptr<Button> text_area_ = nullptr;
  raw_ptr<Button> play_ = nullptr;
  raw_ptr<Button> next_ = nullptr;
  raw_ptr<Button> expand_ = nullptr;
  raw_ptr<views::Label> elapsed_ = nullptr;
  raw_ptr<views::Label> duration_ = nullptr;
  raw_ptr<Progress> progress_ = nullptr;
  raw_ptr<Button> undock_ = nullptr;
  raw_ptr<Button> close_ = nullptr;

  raw_ptr<Button> video_audio_ = nullptr;
  raw_ptr<Button> video_undock_ = nullptr;
  raw_ptr<Button> video_expand_ = nullptr;
  raw_ptr<Button> video_close_ = nullptr;
  raw_ptr<Button> video_play_ = nullptr;
  raw_ptr<Button> video_next_ = nullptr;
  raw_ptr<Progress> video_seek_ = nullptr;
  raw_ptr<views::Label> video_title_ = nullptr;
  raw_ptr<Button> video_title_area_ = nullptr;
  raw_ptr<views::Label> video_time_ = nullptr;
};

BEGIN_METADATA(PipControls, DockView)
END_METADATA

PipControls::Actions::Actions() = default;
PipControls::Actions::Actions(Actions&&) = default;
PipControls::Actions& PipControls::Actions::operator=(Actions&&) = default;
PipControls::Actions::~Actions() = default;

PipControls::PipControls(content::WebContents* contents, Actions actions)
    : contents_(contents), actions_(std::move(actions)) {
  using Style = Button::Style;
  const auto bind = [](const base::RepeatingClosure& closure) {
    return views::Button::PressedCallback(closure);
  };

  back_to_tab_ = AddChildView(std::make_unique<Button>(
      bind(actions_.back_to_tab), Icon::kToTab, Tr(u"Retour à l’onglet"),
      Style::kTile, 14));
  back_to_tab_->SetText(Tr(u"Retour à l’onglet"));
  dock_ = AddChildView(std::make_unique<Button>(
      base::BindRepeating(actions_.dock, true), Icon::kDock,
      Tr(u"Ancrer dans la barre latérale"), Style::kTile, 15));
  audio_ = AddChildView(std::make_unique<Button>(
      base::BindRepeating(actions_.audio_mode, true), Icon::kAudio,
      Tr(u"Réduire en lecteur audio"), Style::kTile, 15));
  if (actions_.show_on) {
    expand_ = AddChildView(std::make_unique<Button>(
        base::BindRepeating(&PipControls::ToggleScreenMenu,
                            base::Unretained(this)),
        Screens().size() <= 1 ? Icon::kFullscreen : Icon::kExpand,
        Screens().size() <= 1 ? Tr(u"Plein écran") : Tr(u"Plein écran sur…"),
        Style::kTile, 14));
    // One screen: straight to full screen, that screen glowing meanwhile.
    expand_->SetHoverCallback(base::BindRepeating(
        [](PipControls* controls, bool hovered) {
          if (hovered && Screens().size() <= 1) {
            ShowScreenPreview(controls->GetWidget(),
                              controls->CurrentDisplayId());
          } else if (!hovered && !controls->screen_menu_) {
            HideScreenPreview();
          }
        },
        base::Unretained(this)));
  }
  close_ = AddChildView(std::make_unique<Button>(
      bind(actions_.close), Icon::kX, Tr(u"Fermer"), Style::kTile, 12));
  play_ = AddChildView(std::make_unique<Button>(
      bind(actions_.play_pause), Icon::kPlay, Tr(u"Lecture"), Style::kRound, 20,
      SK_ColorWHITE, 0.18f));
  next_ = AddChildView(std::make_unique<Button>(
      bind(actions_.next_track), Icon::kNext, Tr(u"Suivant"), Style::kRound, 15,
      SK_ColorWHITE, 0.14f));
  mute_ = AddChildView(std::make_unique<Button>(
      bind(actions_.toggle_mute), Icon::kVolume, Tr(u"Couper le son"),
      Style::kPlain, 15));
  title_ = AddChildView(MakeLabel(Font(12, gfx::Font::Weight::NORMAL),
                                  SK_ColorWHITE, gfx::ALIGN_LEFT));
  time_ = AddChildView(MakeLabel(Font(11, gfx::Font::Weight::NORMAL),
                                 White(0.85f), gfx::ALIGN_RIGHT));
  time_->SetElideBehavior(gfx::NO_ELIDE);
  seek_area_ = AddChildView(std::make_unique<Progress>(
      actions_.seek, kSeekBarHeight, 0.3f, kSeekHoverHeight));

  artwork_ = AddChildView(std::make_unique<Artwork>());
  subtitle_ = AddChildView(MakeLabel(Font(13, gfx::Font::Weight::NORMAL),
                                     kCardSubtitle, gfx::ALIGN_LEFT));
  video_ = AddChildView(std::make_unique<Button>(
      base::BindRepeating(actions_.audio_mode, false), Icon::kVideo,
      Tr(u"Revenir à la vidéo"), Style::kPlain, 16, kCardIcon));
  // The prototype's: white on a white 14 % tile, unlike its neighbors.
  audio_dock_ = AddChildView(std::make_unique<Button>(
      base::BindRepeating(actions_.dock, true), Icon::kDock,
      Tr(u"Ancrer dans la barre latérale"), Style::kTile, 15, SK_ColorWHITE,
      0.14f));
  audio_play_ = AddChildView(std::make_unique<Button>(
      bind(actions_.play_pause), Icon::kPlay, Tr(u"Lecture"), Style::kSolid, 16));
  audio_next_ = AddChildView(std::make_unique<Button>(
      bind(actions_.next_track), Icon::kNext, Tr(u"Suivant"), Style::kPlain, 15));
  elapsed_ = AddChildView(MakeLabel(Font(12, gfx::Font::Weight::NORMAL),
                                    kCardTime, gfx::ALIGN_LEFT));
  elapsed_->SetElideBehavior(gfx::NO_ELIDE);
  duration_ = AddChildView(MakeLabel(Font(12, gfx::Font::Weight::NORMAL),
                                     kCardTime, gfx::ALIGN_RIGHT));
  duration_->SetElideBehavior(gfx::NO_ELIDE);
  audio_progress_ = AddChildView(std::make_unique<Progress>(
      actions_.seek, 4, 0.2f));

  large_play_ = AddChildView(std::make_unique<Button>(
      bind(actions_.play_pause), Icon::kPlay, Tr(u"Lecture / pause"),
      Style::kSquare, 20, SK_ColorWHITE, 0.16f));
  large_next_ = AddChildView(std::make_unique<Button>(
      bind(actions_.next_track), Icon::kNext, Tr(u"Suivant"), Style::kSquare, 17,
      SK_ColorWHITE, 0));
  large_title_ = AddChildView(MakeLabel(Font(15, gfx::Font::Weight::SEMIBOLD),
                                        SK_ColorWHITE, gfx::ALIGN_LEFT));
  large_elapsed_ = AddChildView(MakeLabel(Font(13, gfx::Font::Weight::NORMAL),
                                          SK_ColorWHITE, gfx::ALIGN_LEFT));
  large_elapsed_->SetElideBehavior(gfx::NO_ELIDE);
  large_duration_ = AddChildView(MakeLabel(
      Font(13, gfx::Font::Weight::NORMAL), SK_ColorWHITE, gfx::ALIGN_RIGHT));
  large_duration_->SetElideBehavior(gfx::NO_ELIDE);
  large_progress_ = AddChildView(std::make_unique<Progress>(
      actions_.seek, 5, 0.25f));
  if (actions_.show_on) {
    large_screens_ = AddChildView(std::make_unique<ScreenSwitch>(
        base::BindRepeating(
            [](base::RepeatingCallback<void(int64_t, bool)> show_on,
               int64_t id) { show_on.Run(id, false); },
            actions_.show_on)));
    large_full_ = AddChildView(std::make_unique<Button>(
        base::BindRepeating(
            [](PipControls* controls) {
              controls->actions_.show_on.Run(controls->CurrentDisplayId(),
                                             true);
            },
            base::Unretained(this)),
        Icon::kFullscreen, Tr(u"Plein écran"), Style::kSquare, 20, SK_ColorWHITE,
        0));
  }
  large_to_pip_ = AddChildView(std::make_unique<Button>(
      bind(actions_.to_pip), Icon::kPip, Tr(u"Réduire en Picture-in-Picture"),
      Style::kSquare, 20, SK_ColorWHITE, 0));
  large_close_ = AddChildView(std::make_unique<Button>(
      bind(actions_.close), Icon::kX, Tr(u"Fermer"), Style::kSquare, 16,
      SK_ColorWHITE, 0));

  dock_view_ = AddChildView(std::make_unique<DockView>(this));
  // Docked, the hover of the whole card.
  SetNotifyEnterExitOnChild(true);

  SetAudioMode(false);
  SetHasNextTrack(false);
  observer_ = std::make_unique<Observer>(contents, this);
  UpdateTexts();
}

PipControls::~PipControls() {
  HideScreenPreview();
}

void PipControls::SetAudioMode(bool audio) {
  audio_mode_ = audio;
  if (audio) {
    large_mode_ = false;
  }
  screen_menu_.reset();
  title_->SetFontList(audio ? Font(13, gfx::Font::Weight::SEMIBOLD)
                            : Font(12, gfx::Font::Weight::NORMAL));
  title_->SetEnabledColor(audio ? SkColorSetRGB(0xf0, 0xf0, 0xf0)
                                : SK_ColorWHITE);
  // The card's close is plain, like its other buttons.
  close_->SetLook(audio ? Button::Style::kPlain : Button::Style::kTile,
                  audio ? kCardIcon : SK_ColorWHITE);
  UpdateVisibility();
}

void PipControls::SetCanDock(bool can_dock) {
  can_dock_ = can_dock;
  UpdateVisibility();
}

void PipControls::SetDocked(bool docked, bool dark, SkColor accent) {
  docked_ = docked;
  if (docked) {
    large_mode_ = false;
    screen_menu_.reset();
    dock_view_->SetColors(dark, accent);
  } else {
    dock_extended_ = false;
  }
  UpdateVisibility();
}

void PipControls::SetDockExtended(bool extended) {
  dock_extended_ = extended;
  UpdateVisibility();
}

// static
gfx::Rect PipControls::DockVideoBounds(const gfx::Size& size) {
  const int width = std::max(0, size.width() - 12);
  return gfx::Rect(6, 6, width, (width * 9 + 8) / 16);
}

void PipControls::OnMouseEntered(const ui::MouseEvent& event) {
  if (docked_) {
    dock_view_->SetHovered(true);
    if (actions_.dock_hover) {
      actions_.dock_hover.Run(true);
    }
  }
}

void PipControls::OnMouseExited(const ui::MouseEvent& event) {
  if (docked_) {
    dock_view_->SetHovered(false);
    if (actions_.dock_hover) {
      actions_.dock_hover.Run(false);
    }
  }
}

void PipControls::SetLargeMode(bool large) {
  large_mode_ = large;
  if (large) {
    audio_mode_ = false;
  }
  screen_menu_.reset();
  if (large_screens_) {
    large_screens_->Set(Screens(), CurrentDisplayId());
  }
  UpdateVisibility();
}

void PipControls::UpdateVisibility() {
  // Docked, the card's own controls instead.
  const bool floating = !docked_;
  const bool video = floating && !audio_mode_ && !large_mode_;
  const bool audio = floating && audio_mode_;
  const bool large = floating && large_mode_;
  for (views::View* view : std::initializer_list<views::View*>{
           back_to_tab_, audio_, expand_, next_, mute_, title_, time_,
           seek_area_}) {
    if (view) {
      view->SetVisible(video);
    }
  }
  title_->SetVisible(floating && !large_mode_);
  close_->SetVisible(floating && !large_mode_);
  dock_->SetVisible(video && can_dock_);
  for (views::View* view : std::initializer_list<views::View*>{
           artwork_, subtitle_, video_, audio_next_, elapsed_, duration_,
           audio_progress_}) {
    view->SetVisible(audio);
  }
  audio_dock_->SetVisible(audio && can_dock_);
  for (views::View* view : std::initializer_list<views::View*>{
           large_next_, large_title_, large_elapsed_, large_duration_,
           large_progress_, large_screens_, large_to_pip_, large_full_,
           large_close_}) {
    if (view) {
      view->SetVisible(large);
    }
  }
  play_->SetVisible(play_visible_ && video);
  audio_play_->SetVisible(play_visible_ && audio);
  large_play_->SetVisible(play_visible_ && large);
  dock_view_->SetVisible(docked_);
  dock_view_->UpdateVisibility();
  InvalidateLayout();
  SchedulePaint();
}

void PipControls::SetPlaying(bool playing) {
  playing_ = playing;
  const Icon icon = playing ? Icon::kPause : Icon::kPlay;
  const std::u16string name = playing ? Tr(u"Pause") : Tr(u"Lecture");
  play_->SetIcon(icon, name);
  audio_play_->SetIcon(icon, name);
  large_play_->SetIcon(icon, name);
  dock_view_->SetPlaying(playing);
  UpdateTexts();
}

void PipControls::SetPlayPauseVisible(bool visible) {
  play_visible_ = visible;
  UpdateVisibility();
}

void PipControls::SetHasNextTrack(bool has_next) {
  // Kept in place, dimmed, when the page has no next track: the layout of
  // the mockup stays.
  next_->SetEnabled(has_next);
  audio_next_->SetEnabled(has_next);
  large_next_->SetEnabled(has_next);
  dock_view_->SetHasNext(has_next);
}

void PipControls::SetMuted(bool muted) {
  mute_->SetIcon(muted ? Icon::kMute : Icon::kVolume,
                 muted ? Tr(u"Rétablir le son") : Tr(u"Couper le son"));
}

void PipControls::SetMediaPosition(
    const media_session::MediaPosition& position) {
  position_ = position;
  UpdateTime();
  if (position.playback_rate() != 0 && !position.duration().is_max()) {
    time_timer_.Start(FROM_HERE, base::Milliseconds(500), this,
                      &PipControls::UpdateTime);
  } else {
    time_timer_.Stop();
  }
}

void PipControls::UpdateTime() {
  if (!position_) {
    return;
  }
  const base::TimeDelta duration = position_->duration();
  const base::TimeDelta current =
      std::clamp(position_->GetPosition(), base::TimeDelta(), duration);
  const bool live = duration.is_max();
  const bool known = !live && duration.is_positive();
  const double fraction = known ? current / duration : 0;
  seek_area_->SetFraction(fraction, known);
  audio_progress_->SetFraction(fraction, known);
  large_progress_->SetFraction(fraction, known);
  const std::u16string elapsed = live ? Tr(u"En direct") : FormatTime(current);
  const std::u16string total = known ? FormatTime(duration) : u"";
  time_->SetText(total.empty() ? elapsed
                               : base::StrCat({elapsed, u" / ", total}));
  dock_view_->SetTime(elapsed, total, fraction, known);
  if (elapsed_->GetText() != elapsed || duration_->GetText() != total) {
    elapsed_->SetText(elapsed);
    duration_->SetText(total);
    large_elapsed_->SetText(elapsed);
    large_duration_->SetText(total);
    // The times change width with their digits.
    InvalidateLayout();
  }
}

void PipControls::SetSourceTitle(const std::u16string& source) {
  source_title_ = source;
  UpdateTexts();
}

bool PipControls::HasControlAt(const gfx::Point& point) const {
  for (const views::View* child : children()) {
    if (child->GetVisible() && child->GetCanProcessEventsWithinSubtree() &&
        child->bounds().Contains(point)) {
      return true;
    }
  }
  return false;
}

void PipControls::Layout(PassKey) {
  if (docked_) {
    dock_view_->SetBoundsRect(GetLocalBounds());
    return;
  }
  if (large_mode_) {
    LayoutLarge();
    return;
  }
  const int w = width();
  const int h = height();
  if (audio_mode_) {
    // The card: cover, title and subtitle, back to the video and close; then
    // play, next, elapsed time, progress and duration.
    artwork_->SetBounds(kCardPadding, kCardPadding, kArtworkSize,
                        kArtworkSize);
    close_->SetBounds(w - 10 - kTile, 18, kTile, kTile);
    int left = close_->x();
    if (audio_dock_->GetVisible()) {
      audio_dock_->SetBounds(left - 8 - kTile, 18, kTile, kTile);
      left = audio_dock_->x();
    }
    video_->SetBounds(left - 8 - kTile, 18, kTile, kTile);
    const int text_x = kCardPadding + kArtworkSize + 10;
    const int text_width = video_->x() - 8 - text_x;
    title_->SetBounds(text_x, 14, text_width, 18);
    subtitle_->SetBounds(text_x, 31, text_width, 17);

    const int row_center = h - kCardPadding - kCardPlaySize / 2;
    audio_play_->SetBounds(kCardPadding, row_center - kCardPlaySize / 2,
                           kCardPlaySize, kCardPlaySize);
    audio_next_->SetBounds(52, row_center - kTile / 2, kTile, kTile);
    const int elapsed_width = elapsed_->GetPreferredSize().width();
    const int duration_width = duration_->GetPreferredSize().width();
    CenterVertically(elapsed_, 89, row_center, elapsed_width);
    CenterVertically(duration_, w - kCardPadding - duration_width, row_center,
                     duration_width);
    const int progress_x = elapsed_->bounds().right() + 8;
    const int progress_right =
        duration_width ? duration_->x() - 8 : w - kCardPadding;
    // A taller area than the 4 px bar, easier to click.
    audio_progress_->SetBounds(progress_x, row_center - 10,
                               std::max(0, progress_right - progress_x), 20);
    return;
  }

  // Top row: back to the tab; the audio player, full screen and close.
  back_to_tab_->SetBounds(kPadding, kPadding,
                          back_to_tab_->GetPreferredSize().width(), kTile);
  int x = w - kPadding - kTile;
  close_->SetBounds(x, kPadding, kTile, kTile);
  if (expand_) {
    x -= kTileGap + kTile;
    expand_->SetBounds(x, kPadding, kTile, kTile);
  }
  x -= kTileGap + kTile;
  audio_->SetBounds(x, kPadding, kTile, kTile);
  if (dock_->GetVisible()) {
    x -= kTileGap + kTile;
    dock_->SetBounds(x, kPadding, kTile, kTile);
  }

  // Middle: play / pause and next.
  const int center_y = h / 2;
  const int row_width = kPlaySize + kCenterGap + kNextSize;
  play_->SetBounds(w / 2 - row_width / 2, center_y - kPlaySize / 2, kPlaySize,
                   kPlaySize);
  next_->SetBounds(play_->bounds().right() + kCenterGap,
                   center_y - kNextSize / 2, kNextSize, kNextSize);

  // Bottom row: sound, title, time; above it the progress.
  const int bottom_y = h - kPadding - kTile;
  const int bottom_center = bottom_y + kTile / 2;
  mute_->SetBounds(kPadding, bottom_y, kTile, kTile);
  const int time_width = time_->GetPreferredSize().width();
  CenterVertically(time_, w - kPadding - time_width, bottom_center,
                   time_width);
  const int title_x = mute_->bounds().right() + 8;
  CenterVertically(title_, title_x, bottom_center,
                   time_->x() - 8 - title_x);
  const int bar_center = bottom_y - kSeekBarGap - kSeekBarHeight / 2;
  seek_area_->SetBounds(kPadding, bar_center - kSeekAreaHeight / 2,
                        w - 2 * kPadding, kSeekAreaHeight);
}

void PipControls::LayoutLarge() {
  // Bottom row: play, next, title; screens, small window, full screen,
  // close. Above it: elapsed, progress, duration.
  const int w = width();
  const int row_y = height() - kLargeBottom - kLargeButton;
  int left = kLargePadding;
  large_play_->SetBounds(left, row_y, kLargeButton, kLargeButton);
  left += kLargeButton + kLargeGap;
  large_next_->SetBounds(left, row_y, kLargeButton, kLargeButton);
  left += kLargeButton + kLargeGap + 8;
  int right = w - kLargePadding;
  for (views::View* button : std::initializer_list<views::View*>{
           large_close_, large_full_, large_to_pip_}) {
    if (button) {
      right -= kLargeButton;
      button->SetBounds(right, row_y, kLargeButton, kLargeButton);
      right -= kLargeGap;
    }
  }
  if (large_screens_) {
    const gfx::Size size = large_screens_->GetPreferredSize();
    right -= size.width();
    large_screens_->SetBounds(right, row_y + (kLargeButton - size.height()) / 2,
                              size.width(), size.height());
    right -= kLargeGap;
  }
  large_title_->SetBounds(left, row_y, std::max(0, right - left), kLargeButton);

  const int time_center = row_y - kLargeRowGap - kLargeTimeRow / 2;
  const int elapsed_width = large_elapsed_->GetPreferredSize().width();
  const int duration_width = large_duration_->GetPreferredSize().width();
  CenterVertically(large_elapsed_, kLargePadding, time_center, elapsed_width);
  CenterVertically(large_duration_, w - kLargePadding - duration_width,
                   time_center, duration_width);
  const int progress_x = kLargePadding + elapsed_width + kLargeRowGap;
  const int progress_right =
      w - kLargePadding - duration_width - kLargeRowGap;
  large_progress_->SetBounds(progress_x, time_center - kLargeTimeRow / 2,
                             std::max(0, progress_right - progress_x),
                             kLargeTimeRow);
}

void PipControls::OnPaint(gfx::Canvas* canvas) {
  if (docked_) {
    return;  // The sidebar draws the card under the window.
  }
  if (audio_mode_) {
    canvas->DrawColor(kCardBackground);
  } else if (large_mode_) {
    // linear-gradient(transparent, oklch(0 0 0 / 0.7)) under the bar.
    const int top = std::max(0, height() - kLargeShade);
    const SkPoint points[] = {SkPoint::Make(0, top),
                              SkPoint::Make(0, height())};
    const SkColor4f colors[] = {SkColors::kTransparent,
                                SkColor4f::FromColor(SkColorSetARGB(0xB3, 0, 0, 0))};
    cc::PaintFlags flags;
    flags.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 2, SkTileMode::kClamp));
    canvas->DrawRect(gfx::Rect(0, top, width(), height() - top), flags);
  }
}

void PipControls::ToggleScreenMenu() {
  if (screen_menu_) {
    screen_menu_.reset();
    return;
  }
  if (!GetWidget() ||
      base::TimeTicks::Now() - screen_menu_closed_ < base::Milliseconds(300)) {
    return;  // This click closed it.
  }
  // One screen: no choice to make.
  if (Screens().size() <= 1) {
    HideScreenPreview();
    actions_.show_on.Run(CurrentDisplayId(), true);
    return;
  }
  screen_menu_ = std::make_unique<ScreenMenu>(this, CurrentDisplayId());
}

void PipControls::CloseScreenMenuSoon() {
  screen_menu_closed_ = base::TimeTicks::Now();
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<PipControls> controls) {
                       if (controls) {
                         controls->screen_menu_.reset();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

int64_t PipControls::CurrentDisplayId() const {
  return GetWidget() ? display::Screen::Get()
                           ->GetDisplayMatching(
                               GetWidget()->GetWindowBoundsInScreen())
                           .id()
                     : display::kInvalidDisplayId;
}

void PipControls::UpdateTexts() {
  std::u16string title = media_title_;
  if (title.empty() && contents_) {
    title = contents_->GetTitle();
  }
  title_->SetText(title);
  large_title_->SetText(title);
  // The artist when the page names one, otherwise the site.
  const std::u16string& by = artist_.empty() ? source_title_ : artist_;
  const std::u16string state = playing_ ? Tr(u"en lecture") : Tr(u"en pause");
  subtitle_->SetText(by.empty() ? state : base::StrCat({by, u" · ", state}));
  // Docked, the artist or the site (the button says the state).
  dock_view_->SetTexts(title, by.empty() ? state : by);
}

void PipControls::SetMedia(const std::u16string& title,
                           const std::u16string& artist,
                           const gfx::ImageSkia& artwork) {
  observer_.reset();
  artwork_->SetImage(artwork);
  dock_view_->SetArtwork(artwork);
  OnMetadata(title, artist);
}

void PipControls::OnMetadata(const std::u16string& title,
                             const std::u16string& artist) {
  media_title_ = title;
  artist_ = artist;
  UpdateTexts();
}

void PipControls::OnArtworkImages(
    const std::vector<media_session::MediaImage>& images) {
  media_session::MediaImageManager manager(kArtworkSize, kArtworkSize * 2);
  const std::optional<media_session::MediaImage> image =
      manager.SelectImage(images);
  content::MediaSession* session =
      contents_ ? content::MediaSession::Get(contents_) : nullptr;
  if (!image || !session) {
    artwork_->SetImage(gfx::ImageSkia());
    dock_view_->SetArtwork(gfx::ImageSkia());
    return;
  }
  session->GetMediaImageBitmap(*image, kArtworkSize, kArtworkSize * 2,
                               base::BindOnce(&PipControls::ShowArtwork,
                                              weak_factory_.GetWeakPtr()));
}

void PipControls::ShowArtwork(const SkBitmap& bitmap) {
  if (bitmap.isNull()) {
    artwork_->SetImage(gfx::ImageSkia());
    dock_view_->SetArtwork(gfx::ImageSkia());
    return;
  }
  // The page's images come in any color type (RGBA from a PNG) and an
  // ImageSkia takes only N32.
  SkBitmap n32 = bitmap;
  if (bitmap.colorType() != kN32_SkColorType) {
    n32.reset();
    if (!n32.tryAllocPixels(bitmap.info()
                                .makeColorType(kN32_SkColorType)
                                .makeAlphaType(kPremul_SkAlphaType)) ||
        !bitmap.readPixels(n32.pixmap())) {
      return;
    }
  }
  artwork_->SetImage(gfx::ImageSkia::CreateFrom1xBitmap(n32));
  dock_view_->SetArtwork(gfx::ImageSkia::CreateFrom1xBitmap(n32));
}

BEGIN_METADATA(PipControls)
END_METADATA

}  // namespace bro
