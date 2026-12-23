#include "bro/browser/ui/capture.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/library_panel.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/common/chrome_paths.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/codec/png_codec.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace bro {

namespace {

// Outside the selection (or the page under the pointer).
constexpr SkColor kDim = SkColorSetARGB(0x73, 0x08, 0x0A, 0x14);
constexpr SkColor kDimHover = SkColorSetARGB(0x33, 0x08, 0x0A, 0x14);
// A press that moves less than this is a click (the whole page).
constexpr int kMinDrag = 6;
// The card: its size, its distance from the bottom of the page.
constexpr gfx::Size kCardSize(384, 84);
constexpr int kCardMargin = 22;
constexpr base::TimeDelta kCardShown = base::Seconds(6);

// A page shown in the window, in overlay coordinates.
struct Pane {
  gfx::Rect bounds;
  base::WeakPtr<content::WebContents> contents;
};

void CollectPanes(views::View* view,
                  const gfx::Point& origin,
                  std::vector<Pane>& panes) {
  if (!view->GetVisible()) {
    return;
  }
  if (auto* web = views::AsViewClass<views::WebView>(view);
      web && web->web_contents() && !web->size().IsEmpty()) {
    gfx::Rect bounds = web->GetBoundsInScreen();
    bounds.Offset(-origin.x(), -origin.y());
    panes.push_back({bounds, web->web_contents()->GetWeakPtr()});
    return;
  }
  for (views::View* child : view->children()) {
    CollectPanes(child, origin, panes);
  }
}

void DrawPill(gfx::Canvas* canvas,
              const std::u16string& text,
              const gfx::Point& center,
              const gfx::FontList& font) {
  const int width = gfx::GetStringWidth(text, font) + 28;
  const gfx::Rect pill(center.x() - width / 2, center.y() - 15, width, 30);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetARGB(0xD9, 0x16, 0x18, 0x24));
  canvas->DrawRoundRect(gfx::RectF(pill), 15, flags);
  canvas->DrawStringRectWithFlags(text, font, SK_ColorWHITE, pill,
                                  gfx::Canvas::TEXT_ALIGN_CENTER);
}

// ---- The card -----------------------------------------------------------------

class CaptureCard;

std::unique_ptr<views::Widget>& CardWidget() {
  static base::NoDestructor<std::unique_ptr<views::Widget>> widget;
  return *widget;
}

void CloseCard() {
  if (std::unique_ptr<views::Widget> widget = std::move(CardWidget())) {
    widget->CloseNow();
  }
}

// The card's button.
class CardButton : public views::Button {
  METADATA_HEADER(CardButton, views::Button)

 public:
  explicit CardButton(PressedCallback callback)
      : views::Button(std::move(callback)) {}

  void SetText(std::u16string text) {
    text_ = std::move(text);
    GetViewAccessibility().SetName(text_);
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    flags.setColor(hovered ? (dark ? tokens::kHoverStrongDark
                                   : tokens::kHoverStrongLight)
                           : (dark ? tokens::kFieldDark : tokens::kFieldLight));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.0f,
                          flags);
    canvas->DrawStringRectWithFlags(
        text_, gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM),
        dark ? tokens::kTextDark : tokens::kTextLight, GetLocalBounds(),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  std::u16string text_;
};

BEGIN_METADATA(CardButton)
END_METADATA

// "Capture copiée", its image, "Enregistrer" (then "Afficher").
class CaptureCard : public views::View {
  METADATA_HEADER(CaptureCard, views::View)

 public:
  CaptureCard(SkBitmap bitmap, base::WeakPtr<content::WebContents> contents)
      : bitmap_(std::move(bitmap)), contents_(std::move(contents)) {
    image_ = gfx::ImageSkia::CreateFrom1xBitmap(bitmap_);
    button_ = AddChildView(std::make_unique<CardButton>(
        base::BindRepeating(&CaptureCard::Pressed, base::Unretained(this))));
    button_->SetText(Tr(u"Enregistrer"));
    detail_ = Tr(u"$1 × $2 px",
                 {base::NumberToString16(bitmap_.width()),
                  base::NumberToString16(bitmap_.height())});
  }

  void Layout(PassKey) override {
    const int width = 104;
    button_->SetBounds(this->width() - 16 - width, (height() - 30) / 2, width,
                       30);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(dark ? SkColorSetRGB(0x2C, 0x2D, 0x31) : SK_ColorWHITE);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 14, flags);
    // The image, fitted in 88 × 56.
    const gfx::Rect box(14, (height() - 56) / 2, 88, 56);
    const float scale =
        std::min(box.width() / static_cast<float>(image_.width()),
                 box.height() / static_cast<float>(image_.height()));
    const gfx::Size size(std::max(1, static_cast<int>(image_.width() * scale)),
                         std::max(1, static_cast<int>(image_.height() * scale)));
    const gfx::Rect thumb(box.x() + (box.width() - size.width()) / 2,
                          box.y() + (box.height() - size.height()) / 2,
                          size.width(), size.height());
    {
      gfx::ScopedCanvas scoped(canvas);
      SkPath clip = SkPath::RRect(
          SkRRect::MakeRectXY(gfx::RectToSkRect(thumb), 6, 6));
      canvas->ClipPath(clip, true);
      canvas->DrawImageInt(image_, 0, 0, image_.width(), image_.height(),
                           thumb.x(), thumb.y(), thumb.width(),
                           thumb.height(), true);
    }
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
    canvas->DrawRoundRect(gfx::RectF(thumb), 6, flags);
    const int x = box.right() + 14;
    const int room = button_->x() - 10 - x;
    canvas->DrawStringRect(
        saved_.empty() ? Tr(u"Capture copiée") : Tr(u"Capture enregistrée"),
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
        dark ? tokens::kTextDark : tokens::kTextLight,
        gfx::Rect(x, height() / 2 - 20, room, 20));
    canvas->DrawStringRect(
        saved_.empty() ? detail_ : Tr(u"Dans Téléchargements"),
        gfx::FontList().DeriveWithSizeDelta(-1),
        dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight,
        gfx::Rect(x, height() / 2 + 1, room, 18));
  }

  // Dev aid: --bro-capture-test=…:save.
  void Save() { Pressed(); }

 private:
  void Pressed() {
    if (!saved_.empty()) {
      RevealInFinder(saved_);
      CloseCard();
      return;
    }
    if (saving_) {
      return;
    }
    saving_ = true;
    base::Time::Exploded now;
    base::Time::Now().LocalExplode(&now);
    const std::string name = base::StringPrintf(
        "%s %04d-%02d-%02d %02d.%02d.%02d.png",
        base::UTF16ToUTF8(Tr(u"Capture Bro")).c_str(), now.year, now.month,
        now.day_of_month, now.hour, now.minute, now.second);
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::BLOCK_SHUTDOWN},
        base::BindOnce(
            [](SkBitmap bitmap, std::string name) -> base::FilePath {
              base::FilePath folder;
              if (!base::PathService::Get(chrome::DIR_DEFAULT_DOWNLOADS,
                                          &folder)) {
                return base::FilePath();
              }
              std::optional<std::vector<uint8_t>> png =
                  gfx::PNGCodec::EncodeBGRASkBitmap(
                      bitmap, /*discard_transparency=*/true);
              const base::FilePath path =
                  base::GetUniquePath(folder.AppendASCII(name));
              if (!png || path.empty() || !base::WriteFile(path, *png)) {
                return base::FilePath();
              }
              return path;
            },
            bitmap_, name),
        base::BindOnce(&CaptureCard::Saved, weak_factory_.GetWeakPtr()));
  }

  void Saved(base::FilePath path) {
    saving_ = false;
    if (path.empty()) {
      return;
    }
    if (base::CommandLine::ForCurrentProcess()->HasSwitch(
            "bro-capture-test")) {
      LOG(ERROR) << "Bro capture: enregistrée " << path.value();
    }
    saved_ = path;
    if (contents_) {
      // In the library's images.
      RememberCapture(
          profiles::BroProfileOf(contents_.get())
              ->GetPrefs(),
          path);
    }
    button_->SetText(Tr(u"Afficher"));
    SchedulePaint();
  }

  const SkBitmap bitmap_;
  const base::WeakPtr<content::WebContents> contents_;
  gfx::ImageSkia image_;
  std::u16string detail_;
  raw_ptr<CardButton> button_ = nullptr;
  base::FilePath saved_;
  bool saving_ = false;
  base::WeakPtrFactory<CaptureCard> weak_factory_{this};
};

BEGIN_METADATA(CaptureCard)
END_METADATA

// Copies `bitmap` and shows the card over `parent`, at the bottom of `page`
// (screen coordinates).
void Captured(views::Widget* parent,
              const gfx::Rect& page,
              const SkBitmap& bitmap,
              base::WeakPtr<content::WebContents> contents) {
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
      .WriteImage(bitmap);
  if (base::CommandLine::ForCurrentProcess()->HasSwitch("bro-capture-test")) {
    LOG(ERROR) << "Bro capture: copiée " << bitmap.width() << "x"
               << bitmap.height();
  }
  CloseCard();
  if (!parent) {
    return;
  }
  auto widget = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = parent->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.rounded_corners = gfx::RoundedCornersF(14);
  params.activatable = views::Widget::InitParams::Activatable::kNo;
  params.name = "BroCaptureCard";
  params.bounds = gfx::Rect(page.CenterPoint().x() - kCardSize.width() / 2,
                            page.bottom() - kCardMargin - kCardSize.height(),
                            kCardSize.width(), kCardSize.height());
  widget->Init(std::move(params));
  auto* card = widget->SetContentsView(std::make_unique<CaptureCard>(bitmap, contents));
  card->SetPaintToLayer();
  card->layer()->SetFillsBoundsOpaquely(false);
  widget->ShowInactive();
  // In from slightly lower.
  ui::Layer* layer = card->layer();
  gfx::Transform start;
  start.Translate(0, 12);
  layer->SetTransform(start);
  layer->SetOpacity(0);
  views::AnimationBuilder()
      .Once()
      .SetDuration(base::Milliseconds(220))
      .SetTransform(layer, gfx::Transform(), gfx::Tween::FAST_OUT_SLOW_IN_3)
      .SetOpacity(layer, 1, gfx::Tween::FAST_OUT_SLOW_IN_3);
  views::Widget* raw = widget.get();
  CardWidget() = std::move(widget);
  // Gone after a while, unless saved since (it then stays a little longer).
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](views::Widget* widget) {
            if (CardWidget().get() == widget) {
              CloseCard();
            }
          },
          raw),
      kCardShown + (base::CommandLine::ForCurrentProcess()->HasSwitch(
                        "bro-capture-test")
                        ? base::Seconds(6)
                        : base::TimeDelta()));
  const std::string test =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-capture-test");
  if (test.ends_with(":save")) {
    card->Save();
  }
}

// ---- The overlay -----------------------------------------------------------------

class CaptureView : public views::View {
  METADATA_HEADER(CaptureView, views::View)

 public:
  CaptureView(std::vector<Pane> panes,
              content::WebContents* active,
              base::OnceClosure close)
      : panes_(std::move(panes)), close_(std::move(close)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    GetViewAccessibility().SetRole(ax::mojom::Role::kPane);
    GetViewAccessibility().SetName(Tr(u"Capture"));
    for (size_t i = 0; i < panes_.size(); ++i) {
      if (panes_[i].contents.get() == active) {
        active_ = i;
      }
    }
  }

  // Captures `rect` (overlay coordinates) of pane `index`, or all of it.
  void Capture(size_t index, std::optional<gfx::Rect> rect) {
    if (index >= panes_.size() || !panes_[index].contents) {
      Close();
      return;
    }
    content::WebContents* contents = panes_[index].contents.get();
    content::RenderWidgetHostView* view = contents->GetRenderWidgetHostView();
    if (!view) {
      Close();
      return;
    }
    gfx::Rect source(view->GetViewBounds().size());
    if (rect) {
      gfx::Rect local = *rect;
      local.Offset(-panes_[index].bounds.x(), -panes_[index].bounds.y());
      source.Intersect(local);
    }
    views::Widget* parent = views::Widget::GetTopLevelWidgetForNativeView(
        contents->GetNativeView());
    gfx::Rect page = contents->GetContainerBounds();
    base::WeakPtr<views::Widget> weak_parent =
        parent ? parent->GetWeakPtr() : nullptr;
    view->CopyFromSurface(
        source, gfx::Size(), base::Seconds(3),
        base::BindOnce(
            [](base::WeakPtr<views::Widget> parent, gfx::Rect page,
               base::WeakPtr<content::WebContents> contents,
               const content::CopyFromSurfaceResult& result) {
              if (!result.has_value() || result->bitmap.drawsNothing()) {
                LOG(ERROR) << "Bro capture: échec";
                return;
              }
              Captured(parent.get(), page, result->bitmap, contents);
            },
            weak_parent, page, contents->GetWeakPtr()));
    Close();
  }

  void Close() {
    if (close_) {
      std::move(close_).Run();
    }
  }

  void SetSelectionForTest(const gfx::Rect& rect) {
    pane_ = PaneAt(rect.origin());
    start_ = rect.origin();
    current_ = rect.bottom_right();
    dragging_ = true;
    SchedulePaint();
  }

  std::optional<size_t> PaneAt(const gfx::Point& point) const {
    for (size_t i = 0; i < panes_.size(); ++i) {
      if (panes_[i].bounds.Contains(point)) {
        return i;
      }
    }
    return std::nullopt;
  }

  size_t active() const { return active_; }

  // views::View:
  ui::Cursor GetCursor(const ui::MouseEvent& event) override {
    return ui::Cursor(ui::mojom::CursorType::kCross);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    pane_ = PaneAt(event.location());
    start_ = current_ = event.location();
    dragging_ = false;
    return true;
  }

  bool OnMouseDragged(const ui::MouseEvent& event) override {
    if (!pane_) {
      return true;
    }
    gfx::Point point = event.location();
    point.SetToMax(panes_[*pane_].bounds.origin());
    point.SetToMin(panes_[*pane_].bounds.bottom_right());
    current_ = point;
    if (std::abs(current_.x() - start_.x()) >= kMinDrag ||
        std::abs(current_.y() - start_.y()) >= kMinDrag) {
      dragging_ = true;
    }
    SchedulePaint();
    return true;
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (!pane_) {
      return;
    }
    if (dragging_ && !Selection().IsEmpty()) {
      Capture(*pane_, Selection());
    } else {
      Capture(*pane_, std::nullopt);
    }
  }

  void OnMouseMoved(const ui::MouseEvent& event) override {
    const std::optional<size_t> hover = PaneAt(event.location());
    if (hover != hover_) {
      hover_ = hover;
      SchedulePaint();
    }
  }

  void OnMouseExited(const ui::MouseEvent& event) override {
    hover_.reset();
    SchedulePaint();
  }

  bool OnKeyPressed(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_ESCAPE) {
      Close();
      return true;
    }
    if (event.key_code() == ui::VKEY_RETURN) {
      Capture(hover_.value_or(active_), std::nullopt);
      return true;
    }
    return false;
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::Rect selection = dragging_ ? Selection() : gfx::Rect();
    // Dimmed but the selection, or (lighter) the page under the pointer.
    SkPathBuilder dim;
    dim.addRect(gfx::RectToSkRect(GetLocalBounds()));
    if (!selection.IsEmpty()) {
      dim.addRect(gfx::RectToSkRect(selection));
    }
    dim.setFillType(SkPathFillType::kEvenOdd);
    flags.setColor(kDim);
    canvas->DrawPath(dim.detach(), flags);
    if (selection.IsEmpty() && hover_) {
      const gfx::Rect page = panes_[*hover_].bounds;
      flags.setColor(SkColorSetARGB(0x40, 0xFF, 0xFF, 0xFF));
      canvas->DrawRect(gfx::RectF(page), flags);
      flags.setColor(kDimHover);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(2);
      flags.setColor(SkColorSetARGB(0xCC, 0xFF, 0xFF, 0xFF));
      gfx::RectF ring(page);
      ring.Inset(1);
      canvas->DrawRoundRect(ring, tokens::WebZoneRadius(), flags);
      flags.setStyle(cc::PaintFlags::kFill_Style);
    }
    const gfx::FontList font =
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM);
    if (!selection.IsEmpty()) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1.5f);
      flags.setColor(SK_ColorWHITE);
      gfx::RectF border(selection);
      border.Inset(0.75f);
      canvas->DrawRect(border, flags);
      // Its corners, larger.
      flags.setStyle(cc::PaintFlags::kFill_Style);
      for (const gfx::Point& corner :
           {selection.origin(), selection.top_right(), selection.bottom_left(),
            selection.bottom_right()}) {
        canvas->DrawCircle(gfx::PointF(corner), 3.5f, flags);
      }
      // Its size, under it (or inside when at the bottom).
      const std::u16string size =
          base::NumberToString16(selection.width()) + u" × " +
          base::NumberToString16(selection.height());
      const int below = selection.bottom() + 24;
      DrawPill(canvas, size,
               gfx::Point(selection.CenterPoint().x(),
                          below + 15 < height() ? below : selection.bottom() - 24),
               font);
      return;
    }
    DrawPill(canvas,
             Tr(u"Glissez sur une page pour capturer une zone · cliquez "
                u"pour toute la page · Échap pour annuler"),
             gfx::Point(width() / 2, 34), font);
  }

 private:
  gfx::Rect Selection() const {
    return gfx::BoundingRect(start_, current_);
  }

  std::vector<Pane> panes_;
  size_t active_ = 0;
  std::optional<size_t> hover_;
  std::optional<size_t> pane_;
  gfx::Point start_;
  gfx::Point current_;
  bool dragging_ = false;
  base::OnceClosure close_;
};

BEGIN_METADATA(CaptureView)
END_METADATA

// The overlay over the window's pages, while capturing.
class Overlay : public views::WidgetObserver {
 public:
  static std::unique_ptr<Overlay>& Instance() {
    static base::NoDestructor<std::unique_ptr<Overlay>> instance;
    return *instance;
  }

  explicit Overlay(BrowserView* browser_view) {
    views::View* zone = browser_view->multi_contents_view();
    const gfx::Rect bounds = zone->GetBoundsInScreen();
    std::vector<Pane> panes;
    CollectPanes(zone, bounds.origin(), panes);
    content::WebContents* active =
        browser_view->GetActiveWebContents();

    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_POPUP);
    params.parent = browser_view->GetWidget()->GetNativeView();
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.shadow_type = views::Widget::InitParams::ShadowType::kNone;
    params.activatable = views::Widget::InitParams::Activatable::kYes;
    params.name = "BroCapture";
    params.bounds = bounds;
    widget_->Init(std::move(params));
    view_ = widget_->SetContentsView(std::make_unique<CaptureView>(
        std::move(panes), active, base::BindOnce([] {
          base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
              FROM_HERE, base::BindOnce([] { Instance().reset(); }));
        })));
    view_->SetPaintToLayer();
    view_->layer()->SetFillsBoundsOpaquely(false);
    observation_.Observe(widget_.get());
    widget_->Show();
    widget_->Activate();
    view_->RequestFocus();
    view_->layer()->SetOpacity(0);
    views::AnimationBuilder()
        .Once()
        .SetDuration(base::Milliseconds(140))
        .SetOpacity(view_->layer(), 1, gfx::Tween::LINEAR);

    // Dev aid: --bro-capture-test=X,Y,W,H (or "full"), ":show" to only show
    // the selection, ":save" to save it too.
    const std::string test =
        base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
            "bro-capture-test");
    if (!test.empty()) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(
              [](std::string test) {
                CaptureView* view =
                    Instance() ? Instance()->view_.get() : nullptr;
                if (!view) {
                  return;
                }
                const std::string spec = test.substr(0, test.find(':'));
                std::vector<int> v;
                for (const std::string& part : base::SplitString(
                         spec, ",", base::TRIM_WHITESPACE,
                         base::SPLIT_WANT_NONEMPTY)) {
                  int n = 0;
                  if (base::StringToInt(part, &n)) {
                    v.push_back(n);
                  }
                }
                if (v.size() != 4) {
                  view->Capture(view->active(), std::nullopt);
                  return;
                }
                const gfx::Rect rect(v[0], v[1], v[2], v[3]);
                if (test.ends_with(":show")) {
                  view->SetSelectionForTest(rect);
                  return;
                }
                view->Capture(view->PaneAt(rect.origin()).value_or(0), rect);
              },
              test),
          base::Seconds(1.5));
    }
  }

  ~Overlay() override {
    observation_.Reset();
    view_ = nullptr;
    widget_.reset();
  }

  // views::WidgetObserver: clicking another window cancels.
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    if (!active && !base::CommandLine::ForCurrentProcess()->HasSwitch(
                       "bro-capture-test")) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce([] { Instance().reset(); }));
    }
  }

  void OnWidgetDestroying(views::Widget* widget) override {
    observation_.Reset();
    view_ = nullptr;
  }

 private:
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<CaptureView> view_ = nullptr;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

}  // namespace

void StartCapture(BrowserView* browser_view) {
  if (!browser_view || !browser_view->GetWidget() ||
      !browser_view->multi_contents_view()) {
    return;
  }
  CloseCard();
  Overlay::Instance() = std::make_unique<Overlay>(browser_view);
}

}  // namespace bro
