#include "bro/browser/ui/link_preview.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/browser/ai/link_safety.h"
#include "bro/browser/ai/page_text.h"
#include "bro/browser/ai/page_watch.h"
#include "bro/browser/privacy/link_cleaner.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/ai_mac.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/label.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"

namespace bro {

namespace {

constexpr base::TimeDelta kStill = base::Milliseconds(700);
constexpr int kWidth = 320;
constexpr int kPadding = 14;
constexpr int kImageHeight = 150;
// Between the pointer and the card.
constexpr int kOffset = 18;
// Around the link, where the pointer has not left it yet.
constexpr int kSlack = 4;
constexpr size_t kMaxKnown = 30;
// A page of fewer letters says it all in its description.
constexpr size_t kWorthSummary = 400;

// The link at a point of the page (a fraction of its size): its address, its
// words, whether it acts by its markup, and its boxes (fractions too, as the
// page may be zoomed). Goes through open shadow roots and the frames of the
// same site. `$1`, `$2`: numbers.
constexpr char16_t kFindLink[] = uR"((() => {
  const w = window.innerWidth, h = window.innerHeight;
  let x = w * $1, y = h * $2, left = 0, top = 0;
  let el = document.elementFromPoint(x, y);
  for (let i = 0; el && i < 30; ++i) {
    const inner = el.shadowRoot && el.shadowRoot.elementFromPoint(x, y);
    if (inner && inner !== el) { el = inner; continue; }
    if (el.tagName !== 'IFRAME') break;
    let doc = null;
    try { doc = el.contentDocument; } catch (e) {}
    if (!doc) return null;
    const box = el.getBoundingClientRect();
    const dx = box.left + el.clientLeft, dy = box.top + el.clientTop;
    left += dx; top += dy; x -= dx; y -= dy;
    el = doc.elementFromPoint(x, y);
  }
  let a = el;
  while (a && !(a.matches && a.matches('a[href], area[href]'))) {
    a = a.parentNode || a.host;
  }
  if (!a || typeof a.href !== 'string') return null;
  const boxes = [...a.getClientRects()];
  if (el !== a) boxes.push(el.getBoundingClientRect());
  return {
    href: a.href,
    text: (a.innerText || a.getAttribute('aria-label') || a.title || '')
        .trim().slice(0, 200),
    acts: a.hasAttribute('download') || a.hasAttribute('data-method') ||
        a.hasAttribute('data-confirm') || a.getAttribute('role') === 'button',
    boxes: boxes.slice(0, 20).map(
        (b) => [(b.left + left) / w, (b.top + top) / h, b.width / w,
                b.height / h]),
  };
})())";

std::unique_ptr<views::Label> MakeLabel(int size_delta,
                                        gfx::Font::Weight weight,
                                        int line_height,
                                        size_t max_lines) {
  auto label = std::make_unique<views::Label>();
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  label->SetLineHeight(line_height);
  label->SetMaxLines(max_lines);
  return label;
}

// Development aid: --bro-link-preview-test=X,Y looks at that point of the
// screen, without the pointer, 2 s after the preview is available.
std::optional<gfx::Point> TestPoint() {
  const std::vector<std::string> parts = base::SplitString(
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-link-preview-test"),
      ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
  int x = 0;
  int y = 0;
  if (parts.size() != 2 || !base::StringToInt(parts[0], &x) ||
      !base::StringToInt(parts[1], &y)) {
    return std::nullopt;
  }
  return gfx::Point(x, y);
}

}  // namespace

// The card: the page's image, its site, its title, what it says.
class LinkPreviewView : public views::View {
  METADATA_HEADER(LinkPreviewView, views::View)

 public:
  explicit LinkPreviewView(const std::u16string& host) {
    host_ = AddChildView(
        MakeLabel(-2, gfx::Font::Weight::NORMAL, 14, /*max_lines=*/1));
    host_->SetText(host);
    title_ = AddChildView(
        MakeLabel(0, gfx::Font::Weight::SEMIBOLD, 17, /*max_lines=*/2));
    text_ = AddChildView(
        MakeLabel(-1, gfx::Font::Weight::NORMAL, 17, /*max_lines=*/8));
    note_ = AddChildView(
        MakeLabel(-2, gfx::Font::Weight::NORMAL, 14, /*max_lines=*/1));
    GetViewAccessibility().SetRole(ax::mojom::Role::kTooltip);
    GetViewAccessibility().SetName(host);
  }

  void SetTitle(const std::u16string& title) {
    title_->SetText(title);
    if (!title.empty()) {
      GetViewAccessibility().SetName(title);
    }
  }
  void SetText(const std::u16string& text) { text_->SetText(text); }
  void SetNote(const std::u16string& note) { note_->SetText(note); }
  void SetImage(const gfx::ImageSkia& image) {
    image_ = image;
    SchedulePaint();
  }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kWidth, Arrange(/*apply=*/false));
  }
  void Layout(PassKey) override { Arrange(/*apply=*/true); }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const bool dark = IsDarkTheme(this);
    title_->SetEnabledColor(dark ? tokens::kTextDark : tokens::kTextLight);
    text_->SetEnabledColor(dark ? tokens::kTextSecondaryDark
                                : tokens::kTextSecondaryLight);
    for (views::Label* label : {host_.get(), note_.get()}) {
      label->SetEnabledColor(dark ? tokens::kTextTertiaryDark
                                  : tokens::kTextTertiaryLight);
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (image_.isNull()) {
      return;
    }
    const gfx::RectF box(kPadding, kPadding, kWidth - 2 * kPadding,
                         kImageHeight);
    canvas->Save();
    canvas->ClipPath(
        SkPath::RRect(SkRRect::MakeRectXY(gfx::RectFToSkRect(box), 8, 8)),
        /*do_anti_alias=*/true);
    // Covers the box, its middle kept.
    const float scale = std::max(box.width() / image_.width(),
                                 box.height() / image_.height());
    const int width = std::ceil(image_.width() * scale);
    const int height = std::ceil(image_.height() * scale);
    canvas->DrawImageInt(
        image_, 0, 0, image_.width(), image_.height(),
        std::floor(box.x() - (width - box.width()) / 2),
        std::floor(box.y() - (height - box.height()) / 2), width, height,
        /*filter=*/true);
    canvas->Restore();
  }

 private:
  int Arrange(bool apply) const {
    const int width = kWidth - 2 * kPadding;
    int y = kPadding + (image_.isNull() ? 0 : kImageHeight + 10);
    int gap = 0;
    for (views::Label* label :
         {host_.get(), title_.get(), text_.get(), note_.get()}) {
      const int height =
          label->GetText().empty() ? 0 : label->GetHeightForWidth(width);
      if (height > 0) {
        y += gap;
      }
      if (apply) {
        label->SetBounds(kPadding, y, width, height);
      }
      y += height;
      gap = 4;
    }
    return y + kPadding;
  }

  gfx::ImageSkia image_;
  raw_ptr<views::Label> host_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> text_ = nullptr;
  raw_ptr<views::Label> note_ = nullptr;
};

BEGIN_METADATA(LinkPreviewView)
END_METADATA

LinkPreview::Known::Known() = default;
LinkPreview::Known::Known(const Known&) = default;
LinkPreview::Known& LinkPreview::Known::operator=(const Known&) = default;
LinkPreview::Known::~Known() = default;

LinkPreview::LinkPreview(BrowserView* browser_view, Profile* profile)
    : browser_view_(browser_view), profile_(profile) {
  if (!profile || profile->IsOffTheRecord()) {
    return;
  }
  registrar_.Init(profile->GetPrefs());
  registrar_.Add(spaces::kAiLinkPreviewPref,
                 base::BindRepeating(&LinkPreview::UpdateMonitor,
                                     base::Unretained(this)));
  availability_ = ai::WatchAvailability(base::BindRepeating(
      &LinkPreview::UpdateMonitor, base::Unretained(this)));
  UpdateMonitor();
}

LinkPreview::~LinkPreview() {
  Close();
}

void LinkPreview::UpdateMonitor() {
  if (!ai::IsFeatureOn(profile_->GetPrefs(), spaces::kAiLinkPreviewPref)) {
    Close();
    monitor_.reset();
    window_observation_.Reset();
    return;
  }
  if (monitor_ || window_gone_) {
    return;
  }
  views::Widget* window = browser_view_->GetWidget();
  if (!window) {
    start_timer_.Start(FROM_HERE, base::Seconds(1), this,
                       &LinkPreview::UpdateMonitor);
    return;
  }
  window_observation_.Observe(window);
  monitor_ = views::EventMonitor::CreateWindowMonitor(
      this, window->GetNativeWindow(),
      {ui::EventType::kMouseMoved, ui::EventType::kMouseDragged,
       ui::EventType::kMousePressed, ui::EventType::kMousewheel,
       ui::EventType::kScroll, ui::EventType::kKeyPressed,
       ui::EventType::kKeyReleased});
  if (TestPoint()) {
    timer_.Start(FROM_HERE, base::Seconds(2), this, &LinkPreview::Look);
  }
}

void LinkPreview::OnEvent(const ui::Event& event) {
  const bool shift = event.flags() & ui::EF_SHIFT_DOWN;
  if (event.type() == ui::EventType::kMouseMoved) {
    if (widget_) {
      const gfx::Point point = TestPoint().value_or(monitor_->GetLastMouseLocation());
      if (std::ranges::any_of(link_, [&](const gfx::Rect& box) {
            return box.Contains(point);
          })) {
        return;
      }
    }
    Close();
    if (shift) {
      timer_.Start(FROM_HERE, kStill, this, &LinkPreview::Look);
    }
    return;
  }
  if (event.IsKeyEvent() && event.AsKeyEvent()->key_code() == ui::VKEY_SHIFT) {
    if (event.type() == ui::EventType::kKeyReleased) {
      // A card already there stays, to be read.
      timer_.Stop();
      if (!widget_) {
        Close();
      }
    } else if (!widget_) {
      timer_.Start(FROM_HERE, kStill, this, &LinkPreview::Look);
    }
    return;
  }
  if (event.type() != ui::EventType::kKeyReleased) {
    Close();  // A click, a scroll, a key: something else.
  }
}

void LinkPreview::OnWidgetActivationChanged(views::Widget* widget,
                                            bool active) {
  if (!active) {
    Close();
  }
}

void LinkPreview::OnWidgetDestroying(views::Widget* widget) {
  Close();
  window_gone_ = true;
  monitor_.reset();
  window_observation_.Reset();
}

void LinkPreview::Look() {
  views::Widget* window = browser_view_->GetWidget();
  if (!window || (!window->IsActive() && !TestPoint())) {
    return;
  }
  anchor_ = TestPoint().value_or(monitor_->GetLastMouseLocation());
  for (ContentsWebView* view : browser_view_->GetAllVisibleContentsWebViews()) {
    const gfx::Rect bounds = view->GetBoundsInScreen();
    content::WebContents* contents = view->web_contents();
    if (!contents || bounds.IsEmpty() || !bounds.Contains(anchor_)) {
      continue;
    }
    contents->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
        base::ReplaceStringPlaceholders(
            kFindLink,
            {base::NumberToString16(
                 static_cast<double>(anchor_.x() - bounds.x()) /
                 bounds.width()),
             base::NumberToString16(
                 static_cast<double>(anchor_.y() - bounds.y()) /
                 bounds.height())},
            /*offsets=*/nullptr),
        base::BindOnce(&LinkPreview::OnLinkFound, weak_factory_.GetWeakPtr(),
                       bounds),
        ISOLATED_WORLD_ID_CHROME_INTERNAL);
    return;
  }
}

void LinkPreview::OnLinkFound(gfx::Rect view, base::Value found) {
  // From the page: an address and words to check, boxes to keep in its view.
  const base::DictValue* link = found.GetIfDict();
  const std::string* href = link ? link->FindString("href") : nullptr;
  const base::ListValue* boxes = link ? link->FindList("boxes") : nullptr;
  if (!href || !boxes || widget_) {
    return;
  }
  const GURL url = privacy::CleanUrl(GURL(*href));
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  link_.clear();
  for (const base::Value& box : *boxes) {
    const base::ListValue* sides = box.GetIfList();
    if (!sides || sides->size() != 4) {
      continue;
    }
    auto side = [&](size_t i, int length) {
      const std::optional<double> value = (*sides)[i].GetIfDouble();
      return static_cast<int>(
          std::lround(std::clamp(value.value_or(0), -1.0, 2.0) * length));
    };
    gfx::Rect rect(view.x() + side(0, view.width()),
                   view.y() + side(1, view.height()),
                   std::max(0, side(2, view.width())),
                   std::max(0, side(3, view.height())));
    rect.Outset(kSlack);
    rect.Intersect(view);
    link_.push_back(rect);
  }
  // It may have left meanwhile.
  const gfx::Point point = TestPoint().value_or(monitor_->GetLastMouseLocation());
  if (std::ranges::none_of(link_, [&](const gfx::Rect& box) {
        return box.Contains(point);
      })) {
    return;
  }

  const std::string* text = link->FindString("text");
  ai::LinkRefusal refusal =
      ai::RefusalFor(url, text ? base::UTF8ToUTF16(*text) : u"");
  if (refusal == ai::LinkRefusal::kNone &&
      link->FindBool("acts").value_or(false)) {
    refusal = ai::LinkRefusal::kActs;
  }
  Show(base::UTF8ToUTF16(spaces::SiteOf(url)));
  switch (refusal) {
    case ai::LinkRefusal::kNotPublic:
      view_->SetText(Tr(u"Pas d’aperçu : cette adresse n’est pas celle d’une "
                        u"page publique."));
      Place();
      return;
    case ai::LinkRefusal::kActs:
      view_->SetText(Tr(u"Pas d’aperçu : ce lien peut faire quelque chose "
                        u"(déconnecter, désabonner, supprimer…)."));
      Place();
      return;
    case ai::LinkRefusal::kSecret:
      view_->SetText(Tr(u"Pas d’aperçu : ce lien contient un code "
                        u"personnel."));
      Place();
      return;
    case ai::LinkRefusal::kNone:
      break;
  }
  if (const auto known = known_.find(url); known != known_.end()) {
    view_->SetTitle(known->second.title);
    view_->SetText(known->second.text);
    view_->SetImage(known->second.image);
    view_->SetNote(known->second.by_model
                       ? Tr(u"Résumé par Apple Intelligence")
                       : u"");
    Place();
    return;
  }
  view_->SetText(Tr(u"Je lis la page…"));
  Place();
  fetcher_ = std::make_unique<PageFetcher>(
      url, base::BindOnce(&LinkPreview::OnPage, weak_factory_.GetWeakPtr(),
                          url));
}

void LinkPreview::OnPage(GURL url, PageFetcher::Page page) {
  const ai::PageText& content = page.content;
  if (!page.ok || page.status >= 500 || page.status == 404 ||
      (content.title.empty() && content.text.empty())) {
    view_->SetText(Tr(u"Cette page n’a pas pu être lue."));
    Place();
    return;
  }
  if (known_.size() >= kMaxKnown) {
    known_.clear();
  }
  Known& known = known_[url];
  known.title = base::UTF8ToUTF16(content.title);
  known.text = base::UTF8ToUTF16(content.description);
  const bool sign_in =
      ai::WatchableFrom(url, page.final_url, page.status, content) ==
      ai::Watchable::kSignIn;
  if (sign_in) {
    known.text = Tr(u"Cette page demande de se connecter.");
  }
  view_->SetTitle(known.title);
  view_->SetText(known.text);

  if (const GURL image = page.final_url.Resolve(content.image);
      !content.image.empty()) {
    image_loader_ = FetchPageImage(
        image, base::BindOnce(
                   [](base::WeakPtr<LinkPreview> self, GURL url,
                      gfx::ImageSkia image) {
                     // Not a logo of a few pixels.
                     if (!self || image.width() < 120 || image.height() < 60) {
                       return;
                     }
                     self->known_[url].image = image;
                     self->view_->SetImage(image);
                     self->Place();
                   },
                   weak_factory_.GetWeakPtr(), url));
  }
  if (!sign_in && ai::KnownAvailable() &&
      content.text.size() >= kWorthSummary) {
    view_->SetNote(Tr(u"Résumé en cours…"));
    ai::PreviewPage(
        content.title, content.text,
        base::BindOnce(
            [](base::WeakPtr<LinkPreview> self, GURL url,
               std::u16string summary) {
              if (!self) {
                return;
              }
              if (summary.empty()) {
                self->view_->SetNote(u"");
              } else {
                Known& known = self->known_[url];
                known.text = summary;
                known.by_model = true;
                self->view_->SetText(summary);
                self->view_->SetNote(Tr(u"Résumé par Apple Intelligence"));
              }
              self->Place();
            },
            weak_factory_.GetWeakPtr(), url));
  }
  Place();
}

void LinkPreview::Show(const std::u16string& host) {
  auto view = std::make_unique<LinkPreviewView>(host);
  view_ = view.get();
  auto frame = std::make_unique<PopoverFrame>(
      std::move(view), tokens::kRadiusPopover, gfx::Insets());
  frame_ = frame.get();
  widget_ = ShowPopover(browser_view_->GetWidget(), std::move(frame),
                        gfx::Rect(anchor_, frame_->CardSize()),
                        /*activatable=*/false, "BroLinkPreview");
  // Over the link's neighbors, it must not stop the pointer from leaving.
  IgnorePointer(widget_.get());
}

void LinkPreview::Place() {
  const gfx::Size size = frame_->CardSize();
  const gfx::Rect area =
      display::Screen::Get()->GetDisplayNearestPoint(anchor_).work_area();
  gfx::Rect card(anchor_ + gfx::Vector2d(kOffset / 2, kOffset), size);
  if (card.bottom() > area.bottom()) {
    card.set_y(anchor_.y() - kOffset - size.height());
  }
  card.AdjustToFit(area);
  widget_->SetBounds(PopoverWindowBounds(card));
  frame_->InvalidateLayout();
  frame_->SchedulePaint();
}

void LinkPreview::Close() {
  timer_.Stop();
  weak_factory_.InvalidateWeakPtrs();
  fetcher_.reset();
  image_loader_.reset();
  view_ = nullptr;
  frame_ = nullptr;
  motion::FadeOut(std::move(widget_));
}

}  // namespace bro
