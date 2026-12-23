#include "bro/browser/ui/page_bar.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/timer/timer.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/capture.h"
#include "bro/browser/ui/command_bar.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_view.h"
#include "bro/browser/ui/site_menu.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/split_page_strip.h"
#include "bro/browser/ui/vector_icons/vector_icons.h"
#include "bro/browser/ui/video_pip.h"
#include "bro/browser/webkit/webkit_page.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ssl/chrome_security_state_util.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/security_state/core/security_state.h"
#include "components/tabs/public/tab_interface.h"
#include "components/url_formatter/url_formatter.h"
#include "content/public/browser/favicon_status.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_elider.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/cascading_property.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace bro {

namespace {

// The mockup's measures.
constexpr int kEdge = 8;
constexpr int kButtonSize = 30;
constexpr int kButtonGap = 2;
constexpr int kRightGap = 4;
constexpr int kAddressWidth = 360;
constexpr int kAddressHeight = 30;
// The address keeps this much when the extensions take the room.
constexpr int kAddressMinWidth = 130;
// Five extensions and their button.
constexpr int kExtensionsMaxWidth = 190;
// A split's page narrower than this shows no "Quitter le split" (the site's
// settings and the sidebar have it).
constexpr int kWideSplitPage = 440;
// Arc opens the pages' list after a long press on an arrow.
constexpr base::TimeDelta kLongPress = base::Milliseconds(500);
constexpr int kMaxPages = 12;

SkColor TextColor(bool dark) {
  return dark ? tokens::kTextDark : tokens::kTextLight;
}
SkColor SecondaryColor(bool dark) {
  return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
}
SkColor TertiaryColor(bool dark) {
  return dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
}

// What the bar shows of an address, in its parts.
struct Parts {
  std::u16string scheme;
  // The site: its domain, its port when unusual.
  std::u16string site;
  std::u16string rest;
  bool secure = false;
  bool empty = false;
};

Parts PartsOf(content::WebContents* contents, bool home, bool whole) {
  Parts parts;
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  if (home || !url.is_valid() || url.IsAboutBlank()) {
    parts.empty = true;
    return parts;
  }
  if (url.SchemeIsHTTPOrHTTPS()) {
    // Punycode unless the name is safe to show.
    const std::string host(url.host());
    parts.site = url_formatter::IDNToUnicode(
        whole ? host : url_formatter::StripWWW(host));
    if (url.has_port()) {
      parts.site += u":" + base::UTF8ToUTF16(std::string(url.port()));
    }
    parts.scheme = base::UTF8ToUTF16(std::string(url.scheme())) + u"://";
    if (whole) {
      const std::u16string spec = url_formatter::FormatUrl(
          url, url_formatter::kFormatUrlOmitNothing,
          base::UnescapeRule::SPACES, nullptr, nullptr, nullptr);
      const size_t path =
          spec.find(u'/', std::min(spec.size(), parts.scheme.size()));
      if (path != std::u16string::npos && path + 1 < spec.size()) {
        parts.rest = spec.substr(path);
      }
    }
    // As Chromium judges it (or macOS, for a page of its engine's), not the
    // scheme alone.
    const auto* page = webkit::WebKitPage::FromWebContents(contents);
    parts.secure = page && page->shown()
                       ? page->IsSecure()
                       : chrome_security_state::GetSecurityLevel(contents) ==
                             security_state::SECURE;
    return parts;
  }
  if (url.SchemeIsFile()) {
    parts.site = base::UTF8ToUTF16(url.ExtractFileName());
    if (whole || parts.site.empty()) {
      parts.site = url_formatter::FormatUrl(url);
    }
    return parts;
  }
  if (url.SchemeIs("chrome-extension")) {
    parts.site = whole ? url_formatter::FormatUrl(url) : Tr(u"Extension");
    return parts;
  }
  if (url.SchemeIs("data") || url.SchemeIsBlob()) {
    parts.site = base::UTF8ToUTF16(std::string(url.scheme())) + u":";
    return parts;
  }
  parts.site = url_formatter::FormatUrl(url);
  if (parts.site.ends_with(u'/')) {
    parts.site.pop_back();
  }
  return parts;
}

// The mockup's padlock, in 16 × 16 units.
void PaintLock(gfx::Canvas* canvas, const gfx::RectF& bounds, SkColor color) {
  gfx::ScopedCanvas scoped(canvas);
  canvas->sk_canvas()->translate(bounds.x(), bounds.y());
  canvas->sk_canvas()->scale(bounds.width() / 16.0f, bounds.height() / 16.0f);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.7f);
  canvas->DrawRoundRect(gfx::RectF(3.5f, 7, 9, 6.5f), 1.5f, flags);
  canvas->sk_canvas()->drawLine(5.5f, 7, 5.5f, 5.2f, flags);
  canvas->sk_canvas()->drawLine(10.5f, 7, 10.5f, 5.2f, flags);
  canvas->sk_canvas()->drawArc(SkRect::MakeLTRB(5.5f, 2.7f, 10.5f, 7.7f), 180,
                               180, flags);
}

// 30 px, radius 7, a 16 px icon; a long press or a right click runs `more`
// (the arrows' pages).
class BarButton : public views::Button {
  METADATA_HEADER(BarButton, views::Button)

 public:
  BarButton(PressedCallback callback, Icon icon, std::u16string name)
      : views::Button(std::move(callback)), icon_(icon) {
    motion::FadeHover(this);
    SetName(std::move(name));
    SetPreferredSize(gfx::Size(kButtonSize, kButtonSize));
  }
  BarButton(PressedCallback callback,
            const gfx::VectorIcon& icon,
            std::u16string name)
      : views::Button(std::move(callback)), vector_icon_(&icon) {
    motion::FadeHover(this);
    SetName(std::move(name));
    SetPreferredSize(gfx::Size(kButtonSize, kButtonSize));
  }

  void SetName(std::u16string name) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }
  void SetIcon(Icon icon) {
    if (icon_ != icon) {
      icon_ = icon;
      SchedulePaint();
    }
  }
  void set_more(base::RepeatingClosure more) { more_ = std::move(more); }
  // On a tint, while what it opened shows.
  void SetOn(bool on) {
    on_ = on;
    SchedulePaint();
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    opened_more_ = false;
    if (more_ && GetEnabled()) {
      if (event.IsOnlyRightMouseButton()) {
        more_.Run();
        return true;
      }
      if (event.IsOnlyLeftMouseButton()) {
        long_press_.Start(FROM_HERE, kLongPress,
                          base::BindOnce(&BarButton::OnLongPress,
                                         base::Unretained(this)));
      }
    }
    return views::Button::OnMousePressed(event);
  }
  void OnMouseReleased(const ui::MouseEvent& event) override {
    long_press_.Stop();
    if (opened_more_) {
      opened_more_ = false;
      SetState(STATE_NORMAL);
      return;
    }
    views::Button::OnMouseReleased(event);
  }
  void OnMouseCaptureLost() override {
    long_press_.Stop();
    views::Button::OnMouseCaptureLost();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::RectF bounds(GetLocalBounds());
    const double lit = on_ || GetState() == STATE_PRESSED
                           ? 1
                           : hover_animation().GetCurrentValue();
    if (lit > 0) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(motion::Part(
          GetState() == STATE_PRESSED
              ? (dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight)
              : (dark ? tokens::kHoverDark : tokens::kHoverLight),
          lit));
      canvas->DrawRoundRect(bounds, tokens::kRadiusRow, flags);
    }
    SkColor color = SecondaryColor(dark);
    if (!GetEnabled()) {
      color = SkColorSetA(color, 0x66);
    }
    if (vector_icon_) {
      constexpr int kSize = 20;
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(
          gfx::Vector2d((width() - kSize) / 2, (height() - kSize) / 2));
      gfx::PaintVectorIcon(canvas, *vector_icon_, kSize, color);
      return;
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, icon_, gfx::RectF(c.x() - 8, c.y() - 8, 16, 16), color);
  }

 private:
  void OnLongPress() {
    opened_more_ = true;
    more_.Run();
  }

  Icon icon_ = Icon::kX;
  raw_ptr<const gfx::VectorIcon> vector_icon_ = nullptr;
  bool on_ = false;
  bool opened_more_ = false;
  base::RepeatingClosure more_;
  base::OneShotTimer long_press_;
};

BEGIN_METADATA(BarButton)
END_METADATA

}  // namespace

// The address: the site's name alone in the middle of the bar, with a
// padlock when Chromium finds the page secure; whole, on the left, in the
// developer mode. Plain text, like a link: the field shows under the pointer.
class PageBar::Address : public views::Button {
  METADATA_HEADER(Address, views::Button)

 public:
  explicit Address(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(Tr(u"Modifier l’adresse"));
    // The command bar opens centered on it.
    SetProperty(kAddressOverlayKey, true);
  }

  void Set(Parts parts, bool whole, bool active) {
    parts_ = std::move(parts);
    whole_ = whole;
    active_ = active;
    SchedulePaint();
  }
  // The pointer is over the location bar lying on it.
  void SetHoveredOver(bool hovered) {
    if (hovered_over_ != hovered) {
      hovered_over_ = hovered;
      SchedulePaint();
    }
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const bool hovered = hovered_over_ || GetState() == STATE_HOVERED ||
                         GetState() == STATE_PRESSED;
    if (hovered) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(dark ? tokens::kHoverStrongDark
                          : tokens::kHoverStrongLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()),
                            tokens::kRadiusAddressField, flags);
    }
    if (whole_ && !parts_.empty) {
      PaintWhole(canvas, dark);
      return;
    }
    constexpr int kLock = 12;
    constexpr int kGap = 6;
    constexpr int kMargin = 12;
    const gfx::FontList font = gfx::FontList().DeriveWithWeight(
        parts_.empty ? gfx::Font::Weight::NORMAL : gfx::Font::Weight::MEDIUM);
    const int lock = parts_.secure ? kLock + kGap : 0;
    const int room = std::max(0, width() - 2 * kMargin - lock);
    // Too long, its start goes: the end is the site itself.
    const std::u16string text =
        parts_.empty
            ? gfx::ElideText(Tr(u"Rechercher ou saisir une adresse"), font,
                             room, gfx::ELIDE_TAIL)
            : gfx::ElideText(parts_.site, font, room, gfx::ELIDE_HEAD);
    const int text_width = std::min(room, gfx::GetStringWidth(text, font));
    int x = (width() - lock - text_width) / 2;
    if (parts_.secure) {
      PaintLock(canvas,
                gfx::RectF(x, (height() - kLock) / 2.0f, kLock, kLock),
                TertiaryColor(dark));
      x += lock;
    }
    canvas->DrawStringRectWithFlags(
        text, font,
        parts_.empty ? TertiaryColor(dark)
                     : (active_ ? TextColor(dark) : SecondaryColor(dark)),
        gfx::Rect(x, 0, text_width + 2, height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  void PaintWhole(gfx::Canvas* canvas, bool dark) {
    const gfx::FontList font("Menlo, 12px");
    int x = 6;
    if (parts_.secure) {
      PaintLock(canvas, gfx::RectF(x, (height() - 13) / 2.0f, 13, 13),
                dark ? SkColorSetRGB(0x5F, 0xC4, 0x8E)
                     : SkColorSetRGB(0x2E, 0x8B, 0x57));
      x += 13 + 8;
    }
    auto draw = [&](const std::u16string& text, SkColor color) {
      const int room = width() - 6 - x;
      if (text.empty() || room <= 0) {
        return;
      }
      const int text_width = gfx::GetStringWidth(text, font);
      canvas->DrawStringRectWithFlags(
          gfx::ElideText(text, font, room, gfx::ELIDE_TAIL), font, color,
          gfx::Rect(x, 0, std::min(room, text_width + 2), height()),
          gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
      x += text_width;
    };
    draw(parts_.scheme, TertiaryColor(dark));
    draw(parts_.site, TextColor(dark));
    draw(parts_.rest, TertiaryColor(dark));
  }

  Parts parts_;
  bool whole_ = false;
  bool active_ = false;
  bool hovered_over_ = false;
};

BEGIN_METADATA(PageBar, Address)
END_METADATA

// Over the address, the borrowed location bar.
class PageBar::LoanHost : public views::View {
  METADATA_HEADER(LoanHost, views::View)

 public:
  explicit LoanHost(Address* address) : address_(address) {
    SetLayoutManager(std::make_unique<views::FillLayout>());
    SetNotifyEnterExitOnChild(true);
    AddPreTargetHandler(&moves_);
  }
  ~LoanHost() override { RemovePreTargetHandler(&moves_); }
  void OnMouseEntered(const ui::MouseEvent& event) override {
    address_->SetHoveredOver(true);
  }
  void OnMouseExited(const ui::MouseEvent& event) override {
    address_->SetHoveredOver(false);
  }

 private:
  // The pointer back over the address after the command bar covered it: Views,
  // which did not see it leave, sends no "entered".
  class Moves : public ui::EventHandler {
   public:
    explicit Moves(Address* address) : address_(address) {}
    void OnMouseEvent(ui::MouseEvent* event) override {
      if (event->type() == ui::EventType::kMouseMoved) {
        address_->SetHoveredOver(true);
      }
    }

   private:
    const raw_ptr<Address> address_;
  };

  const raw_ptr<Address> address_;
  Moves moves_{address_};
};

BEGIN_METADATA(PageBar, LoanHost)
END_METADATA

// The borrowed extensions: Chromium's animated layout shows as many as the
// room it is told to have.
class PageBar::ExtensionsHost : public views::View {
  METADATA_HEADER(ExtensionsHost, views::View)

 public:
  ExtensionsHost() { SetLayoutManager(std::make_unique<views::FillLayout>()); }

  void set_room(int room) { room_ = room; }
  int WantedWidth() const {
    return children().empty()
               ? 0
               : std::min(room_, children().front()->GetPreferredSize().width());
  }

  views::SizeBounds GetAvailableSize(const views::View* child) const override {
    return views::SizeBounds(room_, kButtonSize);
  }
  void ChildPreferredSizeChanged(views::View* child) override {
    PreferredSizeChanged();
  }

 private:
  int room_ = kExtensionsMaxWidth;
};

BEGIN_METADATA(PageBar, ExtensionsHost)
END_METADATA

PageBar::PageBar(BrowserView* browser_view, views::WebView* contents_view)
    : browser_view_(browser_view), contents_view_(contents_view) {
  auto unretained = base::Unretained(this);
  strip_ = AddChildView(
      std::make_unique<SplitPageStrip>(browser_view, contents_view));
  // With the sidebar hidden, its button is here (Arc's).
  sidebar_button_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(
          [](PageBar* bar) {
            if (SidebarView* sidebar = bar->Sidebar()) {
              sidebar->ToggleSidebar();
            }
          },
          unretained),
      kSidebarIcon, Tr(u"Afficher la barre latérale")));
  auto* back = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::Navigate, unretained, -1), kBackIcon,
      Tr(u"Page précédente")));
  back->set_more(base::BindRepeating(&PageBar::ShowPages, unretained,
                                     base::Unretained(back), /*back=*/true));
  back_ = back;
  auto* forward = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::Navigate, unretained, 1), kForwardIcon,
      Tr(u"Page suivante")));
  forward->set_more(base::BindRepeating(&PageBar::ShowPages, unretained,
                                        base::Unretained(forward),
                                        /*back=*/false));
  forward_ = forward;
  reload_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::Reload, unretained), Icon::kReload,
      Tr(u"Recharger la page")));
  address_ = AddChildView(std::make_unique<Address>(
      base::BindRepeating(&PageBar::EditAddress, unretained)));
  address_host_ = AddChildView(std::make_unique<LoanHost>(address_));

  // The developer mode's.
  copy_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(
          [](PageBar* bar) {
            if (content::WebContents* contents =
                    bar->contents_view_->web_contents()) {
              ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
                  .WriteText(
                      base::UTF8ToUTF16(contents->GetVisibleURL().spec()));
            }
          },
          unretained),
      Icon::kLink, Tr(u"Copier l’adresse")));
  capture_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(
          [](PageBar* bar) { StartCapture(bar->browser_view_); }, unretained),
      Icon::kCapture, Tr(u"Capture d’écran")));
  inspect_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::RunDevCommand, unretained,
                          IDC_DEV_TOOLS_INSPECT),
      Icon::kTarget, Tr(u"Inspecter un élément")));
  dev_tools_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::RunDevCommand, unretained,
                          IDC_DEV_TOOLS_TOGGLE),
      Icon::kCode, Tr(u"Outils de développement")));

  // Only while the page has a video.
  pip_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(
          [](PageBar* bar) {
            if (content::WebContents* contents =
                    bar->contents_view_->web_contents()) {
              VideoPip::For(contents)->Toggle();
            }
          },
          unretained),
      Icon::kPip, Tr(u"Mini lecteur")));
  pip_->SetVisible(false);
  extensions_host_ = AddChildView(std::make_unique<ExtensionsHost>());
  site_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::ShowSiteSettings, unretained),
      Icon::kSliders, Tr(u"Menu du site")));
  unsplit_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::EndSplit, unretained, /*keep_this=*/true),
      Icon::kUnsplit, Tr(u"Quitter le split")));
  remove_ = AddChildView(std::make_unique<BarButton>(
      base::BindRepeating(&PageBar::EndSplit, unretained, /*keep_this=*/false),
      Icon::kX, Tr(u"Retirer du split")));

  // Over the pages' background, which is a layer of its own.
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  // Borrowed toolbar buttons pick their colors against this one.
  views::SetCascadingColorProviderColor(this, views::kCascadingBackgroundColor,
                                        kColorToolbar);
  prefs_.Init(browser_view->GetProfile()->GetPrefs());
  for (const char* pref :
       {spaces::kPageToolbarPref, spaces::kDevModeSitesPref}) {
    prefs_.Add(pref,
               base::BindRepeating(&PageBar::Refresh, base::Unretained(this)));
  }
  attached_subscription_ = contents_view->AddWebContentsAttachedCallback(
      base::BindRepeating(&PageBar::OnAttached, unretained));
  SetVisible(false);
}

PageBar::~PageBar() {
  if (lender_) {
    lender_->TakeBack(this);
  }
}

// static
std::unique_ptr<SplitStrip> PageBar::Create(BrowserView* browser_view,
                                            views::WebView* contents_view) {
  return std::make_unique<PageBar>(browser_view, contents_view);
}

// static
PageBar* PageBar::ActiveIn(BrowserView* browser_view) {
  MultiContentsView* pages =
      browser_view ? browser_view->multi_contents_view() : nullptr;
  ContentsContainerView* page =
      pages ? pages->GetActiveContentsContainerView() : nullptr;
  auto* bar = page ? static_cast<PageBar*>(page->bro_strip()) : nullptr;
  return bar && bar->mode_ == Mode::kBar ? bar : nullptr;
}

void PageBar::EditAddress() {
  // Activating the page may close what this runs from: bound first.
  SidebarView* sidebar = Sidebar();
  Activate();
  if (sidebar && sidebar->command_bar()) {
    // Under the command bar, the address does not see the pointer leave.
    address_->SetHoveredOver(false);
    sidebar->command_bar()->ShowAt(address_);
  }
}

void PageBar::ShowSiteSettings() {
  SpacesController* controller = Controller();
  content::WebContents* contents = contents_view_->web_contents();
  if (!controller || !contents || SiteMenu::ClosedJustNow()) {
    return;
  }
  Activate();
  auto* button = static_cast<BarButton*>(site_.get());
  button->SetOn(true);
  SiteMenu::Show(browser_view_, controller, contents, site_,
                 base::BindOnce(
                     [](base::WeakPtr<PageBar> bar) {
                       if (bar) {
                         static_cast<BarButton*>(bar->site_.get())
                             ->SetOn(false);
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void PageBar::Update(bool in_split, bool active) {
  in_split_ = in_split;
  active_ = active;
  if (!controller_subscription_) {
    // The window's sidebar did not exist yet when the bar was made.
    if (SpacesController* controller = Controller()) {
      controller_subscription_ = controller->RegisterOnChanged(
          base::BindRepeating(&PageBar::Refresh, base::Unretained(this)));
    }
  }
  Refresh();
}

bool PageBar::IsPositionInWindowCaption(const gfx::Point& point) const {
  if (mode_ != Mode::kBar || !GetLocalBounds().Contains(point)) {
    return false;
  }
  return std::ranges::none_of(children(), [&](const views::View* child) {
    return child->GetVisible() && child->bounds().Contains(point);
  });
}

views::View* PageBar::address_host() {
  return address_host_;
}

views::View* PageBar::extensions_host() {
  return extensions_host_;
}

void PageBar::OnLoanChanged() {
  address_host_->SetVisible(!address_host_->children().empty());
  extensions_host_->SetVisible(mode_ == Mode::kBar &&
                               !extensions_host_->children().empty());
  InvalidateLayout();
}

gfx::Size PageBar::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  int height = 0;
  switch (mode_) {
    case Mode::kHidden:
      break;
    case Mode::kSplitStrip:
      height = kSplitStripHeight;
      break;
    case Mode::kBar:
      height = kPageBarHeight;
      break;
  }
  return gfx::Size(available_size.width().value_or(0), height);
}

void PageBar::Layout(PassKey) {
  strip_->SetBoundsRect(GetLocalBounds());
  if (mode_ != Mode::kBar) {
    return;
  }
  const int y = (height() - 1 - kButtonSize) / 2;
  int left = kEdge;
  for (views::View* button :
       {sidebar_button_.get(), back_.get(), forward_.get(), reload_.get()}) {
    if (button->GetVisible()) {
      button->SetBounds(left, y, kButtonSize, kButtonSize);
      left += kButtonSize + kButtonGap;
    }
  }
  int right = width() - kEdge;
  unsplit_->SetVisible(in_split_ && width() >= kWideSplitPage);
  for (views::View* button :
       {remove_.get(), unsplit_.get(), site_.get(), pip_.get()}) {
    if (button->GetVisible()) {
      right -= kButtonSize;
      button->SetBounds(right, y, kButtonSize, kButtonSize);
      right -= kRightGap;
    }
  }
  if (extensions_host_->GetVisible()) {
    extensions_host_->set_room(std::clamp(
        right - left - kAddressMinWidth, 0, kExtensionsMaxWidth));
    const int wanted = extensions_host_->WantedWidth();
    right -= wanted;
    extensions_host_->SetBounds(right, y, wanted, kButtonSize);
    right -= kRightGap;
  }
  for (views::View* button :
       {dev_tools_.get(), inspect_.get(), capture_.get(), copy_.get()}) {
    if (button->GetVisible()) {
      right -= kButtonSize;
      button->SetBounds(right, y, kButtonSize, kButtonSize);
      right -= kButtonGap;
    }
  }
  const int address_y = (height() - 1 - kAddressHeight) / 2;
  gfx::Rect address;
  if (dev_mode_) {
    address = gfx::Rect(left, address_y, std::max(0, right - 4 - left),
                        kAddressHeight);
  } else {
    // In the middle of the page while it fits, else of what is left.
    const int room = std::max(0, right - 4 - (left + 4));
    const int address_width = std::min(kAddressWidth, room);
    const int x = std::clamp((width() - address_width) / 2, left + 4,
                             left + 4 + room - address_width);
    address = gfx::Rect(x, address_y, address_width, kAddressHeight);
  }
  address_->SetBoundsRect(address);
  address_host_->SetBoundsRect(address);
}

void PageBar::OnPaint(gfx::Canvas* canvas) {
  if (mode_ != Mode::kBar) {
    return;
  }
  const bool dark = IsDarkTheme(this);
  // The page card's background, with its top corners (a full screen window's
  // page has none).
  const bool square = GetWidget() && GetWidget()->IsFullscreen() && !in_split_;
  const float r = square ? 0 : tokens::WebZoneRadius();
  const SkVector radii[4] = {{r, r}, {r, r}, {0, 0}, {0, 0}};
  SkRRect card;
  card.setRectRadii(gfx::RectToSkRect(GetLocalBounds()), radii);
  const SkPath path = SkPath::RRect(card);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(dark ? tokens::kWebZoneDark : tokens::kWebZoneLight);
  canvas->DrawPath(path, flags);
  if (dev_mode_) {
    // The mockup's stripes: 8 px of the Space's color at 6 %, 8 px without.
    gfx::ScopedCanvas scoped(canvas);
    canvas->ClipPath(path, /*do_anti_alias=*/true);
    cc::PaintFlags stripes;
    stripes.setAntiAlias(true);
    stripes.setStyle(cc::PaintFlags::kStroke_Style);
    stripes.setStrokeWidth(8);
    stripes.setColor(SkColorSetA(Accent(), dark ? 0x1C : 0x10));
    // 16 px apart across the stripes, at 45°.
    constexpr float kStep = 22.63f;
    for (float x = -height(); x < width() + height(); x += kStep) {
      canvas->DrawLine(gfx::PointF(x - 8, height() + 8),
                       gfx::PointF(x + height() + 8, -8), stripes);
    }
  }
  canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1),
                   dark ? tokens::kHairDark : tokens::kHairLight);
}

void PageBar::OnThemeChanged() {
  SplitStrip::OnThemeChanged();
  SchedulePaint();
}

void PageBar::ChildPreferredSizeChanged(views::View* child) {
  InvalidateLayout();
}

void PageBar::DidStartLoading() {
  Refresh();
}

void PageBar::DidStopLoading() {
  Refresh();
}

void PageBar::NavigationEntryCommitted(
    const content::LoadCommittedDetails& details) {
  Refresh();
}

void PageBar::DidChangeVisibleSecurityState() {
  Refresh();
}

void PageBar::DidToggleFullscreenModeForTab(bool entered_fullscreen,
                                            bool will_cause_resize) {
  Refresh();
}

PageBar::Mode PageBar::WantedMode() const {
  if (!IsToolbarInSidebar(browser_view_)) {
    return Mode::kHidden;
  }
  // A page's own full screen (a video) is the page alone.
  content::WebContents* contents = contents_view_->web_contents();
  if (contents && contents->IsFullscreen()) {
    return Mode::kHidden;
  }
  if (browser_view_->GetProfile()->GetPrefs()->GetBoolean(
          spaces::kPageToolbarPref)) {
    return Mode::kBar;
  }
  return in_split_ ? Mode::kSplitStrip : Mode::kHidden;
}

void PageBar::Refresh() {
  content::WebContents* contents = contents_view_->web_contents();
  if (contents != web_contents()) {
    Observe(contents);
    video_subscription_ = {};
  }
  VideoPip* video = contents ? VideoPip::For(contents) : nullptr;
  if (video && !video_subscription_) {
    video_subscription_ = video->RegisterOnChanged(
        base::BindRepeating(&PageBar::Refresh, base::Unretained(this)));
  }
  const Mode mode = WantedMode();
  const bool bar = mode == Mode::kBar;
  const GURL url = contents ? contents->GetVisibleURL() : GURL();
  const bool dev_mode =
      bar && IsDevModeOn(browser_view_->GetProfile()->GetPrefs(), url);
  if (mode != mode_ || dev_mode != dev_mode_) {
    mode_ = mode;
    dev_mode_ = dev_mode;
    SetVisible(mode != Mode::kHidden);
    PreferredSizeChanged();
  }
  strip_->SetVisible(mode == Mode::kSplitStrip);
  if (mode == Mode::kSplitStrip) {
    strip_->Update(active_);
  }
  const bool sidebar_hidden = IsSidebarHidden(browser_view_);
  sidebar_button_->SetVisible(bar && sidebar_hidden && IsFirstPage());
  for (views::View* view : {back_.get(), forward_.get(), reload_.get()}) {
    // In the developer mode they are in the sidebar, while it shows.
    view->SetVisible(bar && (!dev_mode || sidebar_hidden));
  }
  for (views::View* view :
       {copy_.get(), capture_.get(), inspect_.get(), dev_tools_.get()}) {
    view->SetVisible(dev_mode);
  }
  address_->SetVisible(bar);
  site_->SetVisible(bar);
  pip_->SetVisible(bar && video && video->IsAvailable());
  if (pip_->GetVisible()) {
    const bool in_mini_player = video->IsInMiniPlayer();
    auto* pip = static_cast<BarButton*>(pip_.get());
    pip->SetOn(in_mini_player);
    const std::u16string keys = shortcuts::ShortcutLabel(IDC_BRO_MINI_PLAYER);
    pip->SetName((in_mini_player ? Tr(u"Remettre la vidéo dans la page")
                                 : Tr(u"Mini lecteur")) +
                 (keys.empty() ? u"" : u"  " + keys));
  }
  remove_->SetVisible(bar && in_split_);
  unsplit_->SetVisible(bar && in_split_ && width() >= kWideSplitPage);

  if (contents) {
    content::NavigationController& nav = contents->GetController();
    // A page of macOS's engine has its own pages, which the tab doesn't know.
    const auto* page = webkit::WebKitPage::FromWebContents(contents);
    const bool safari = page && page->shown();
    back_->SetEnabled(nav.CanGoBack() || (safari && page->CanGoToOffset(-1)));
    forward_->SetEnabled(nav.CanGoForward() ||
                         (safari && page->CanGoToOffset(1)));
    auto* reload = static_cast<BarButton*>(reload_.get());
    const bool loading = contents->IsLoading();
    reload->SetIcon(loading ? Icon::kX : Icon::kReload);
    reload->SetName(loading ? Tr(u"Arrêter le chargement")
                            : Tr(u"Recharger la page"));
  }
  if (bar) {
    SpacesController* controller = Controller();
    tabs::TabInterface* tab = Tab();
    address_->Set(
        PartsOf(contents, controller && tab && controller->IsHomeTab(tab),
                dev_mode),
        dev_mode, active_ || !in_split_);
  }

  // Chromium's location bar and extensions follow the active page.
  if (SidebarView* sidebar = Sidebar()) {
    if (bar && active_) {
      lender_ = sidebar->header()->GetWeakPtr();
      lender_->LendTo(this, /*with_navigation=*/dev_mode);
    } else {
      sidebar->header()->TakeBack(this);
    }
  }
  InvalidateLayout();
  SchedulePaint();
}

void PageBar::OnAttached(views::WebView* contents_view) {
  Refresh();
}

SidebarView* PageBar::Sidebar() const {
  return SidebarView::ForWindow(browser_view_->browser());
}

bool PageBar::IsFirstPage() const {
  MultiContentsView* pages = browser_view_->multi_contents_view();
  // In the split's order: column after column, from the left.
  return pages && pages->contents_container_views()[0]->Contains(this);
}

SpacesController* PageBar::Controller() const {
  return SpacesController::FromWindow(browser_view_->browser());
}

tabs::TabInterface* PageBar::Tab() const {
  content::WebContents* contents = contents_view_->web_contents();
  return contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                  : nullptr;
}

SkColor PageBar::Accent() const {
  SpacesController* controller = Controller();
  return controller ? spaces::AccentColor(controller->active_space().hue)
                    : tokens::kAccentPerso;
}

void PageBar::Activate() {
  SpacesController* controller = Controller();
  tabs::TabInterface* tab = Tab();
  if (controller && tab && !controller->IsActiveTab(tab)) {
    controller->ActivateTab(tab);
  }
}

void PageBar::Navigate(int offset, const ui::Event& event) {
  content::WebContents* contents = contents_view_->web_contents();
  if (!contents) {
    return;
  }
  if (auto* page = webkit::WebKitPage::FromWebContents(contents);
      page && page->shown() && !event.IsCommandDown() &&
      page->GoToOffset(offset)) {
    return;
  }
  content::NavigationController& nav = contents->GetController();
  if (!(offset < 0 ? nav.CanGoBack() : nav.CanGoForward())) {
    return;
  }
  // ⌘-click: that page in a new tab.
  if (event.IsCommandDown()) {
    content::NavigationEntry* entry = nav.GetEntryAtOffset(offset);
    if (SpacesController* controller = Controller(); entry && controller) {
      controller->OpenInNewTab(entry->GetVirtualURL());
    }
    return;
  }
  if (offset < 0) {
    nav.GoBack();
  } else {
    nav.GoForward();
  }
}

void PageBar::Reload(const ui::Event& event) {
  content::WebContents* contents = contents_view_->web_contents();
  if (!contents) {
    return;
  }
  if (contents->IsLoading()) {
    contents->Stop();
    return;
  }
  contents->GetController().Reload(event.IsShiftDown()
                                       ? content::ReloadType::BYPASSING_CACHE
                                       : content::ReloadType::NORMAL,
                                   /*check_for_repost=*/true);
}

void PageBar::ShowPages(views::View* button, bool back) {
  const gfx::Rect bounds = button->GetBoundsInScreen();
  BroMenu::ShowAt(
      this, gfx::Point(bounds.x(), bounds.bottom() + 4),
      base::BindRepeating(
          [](base::WeakPtr<PageBar> bar, bool back) {
            BroMenu::Page page;
            content::WebContents* contents =
                bar ? bar->contents_view_->web_contents() : nullptr;
            if (!contents) {
              return page;
            }
            content::NavigationController& nav = contents->GetController();
            const int current = nav.GetCurrentEntryIndex();
            const int step = back ? -1 : 1;
            for (int i = current + step;
                 i >= 0 && i < nav.GetEntryCount() &&
                 static_cast<int>(page.items.size()) < kMaxPages;
                 i += step) {
              content::NavigationEntry* entry = nav.GetEntryAtIndex(i);
              BroMenu::Item item;
              item.text = entry->GetTitleForDisplay();
              if (const content::FaviconStatus& favicon = entry->GetFavicon();
                  favicon.valid) {
                item.image = ui::ImageModel::FromImage(favicon.image);
              } else {
                item.icon = Icon::kGlobe;
              }
              item.run = base::BindRepeating(
                  [](base::WeakPtr<content::WebContents> contents, int index) {
                    if (contents &&
                        index < contents->GetController().GetEntryCount()) {
                      contents->GetController().GoToIndex(index);
                    }
                  },
                  contents->GetWeakPtr(), i);
              page.items.push_back(std::move(item));
            }
            return page;
          },
          weak_factory_.GetWeakPtr(), back),
      Accent());
}

void PageBar::EndSplit(bool keep_this) {
  SpacesController* controller = Controller();
  tabs::TabInterface* tab = Tab();
  if (!controller || !tab) {
    return;
  }
  if (keep_this) {
    controller->Unsplit(tab);
    controller->ActivateTab(tab);
  } else {
    controller->RemoveFromSplit(tab);
  }
}

void PageBar::RunDevCommand(int command_id) {
  Activate();
  chrome::ExecuteCommand(browser_view_->browser(), command_id);
}

BEGIN_METADATA(PageBar)
END_METADATA

bool HasDevMode(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

bool IsDevModeOn(PrefService* prefs, const GURL& url) {
  if (!HasDevMode(url)) {
    return false;
  }
  return prefs->GetDict(spaces::kDevModeSitesPref)
      .FindBool(url.host())
      .value_or(net::IsLocalhost(url));
}

void SetDevMode(PrefService* prefs, const GURL& url, bool on) {
  if (!HasDevMode(url)) {
    return;
  }
  ScopedDictPrefUpdate sites(prefs, spaces::kDevModeSitesPref);
  if (on == net::IsLocalhost(url)) {
    sites->Remove(url.host());
  } else {
    sites->Set(url.host(), on);
  }
}

}  // namespace bro
