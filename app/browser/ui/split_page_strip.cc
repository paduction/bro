#include "bro/browser/ui/split_page_strip.h"

#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/webview/webview.h"
#include "url/gurl.h"

namespace bro {

namespace {

// --pg / --pg2 / --pgbar of the mockup's page card, light and dark.
SkColor PageText(bool dark, bool primary) {
  if (dark) {
    return primary ? tokens::kTextDark : tokens::kTextSecondaryDark;
  }
  return primary ? tokens::kTextLight : tokens::kTextSecondaryLight;
}

SkColor PageBar(bool dark) {
  return dark ? tokens::kHairDark : tokens::kHairLight;
}

std::u16string DomainOf(const GURL& url) {
  std::string host(url.host());
  if (host.starts_with("www.")) {
    host = host.substr(4);
  }
  return base::UTF8ToUTF16(host.empty() ? url.spec() : host);
}

}  // namespace

// 20 px, radius 5, secondary icon, --pgbar background on hover.
class SplitPageStrip::StripButton : public views::Button {
  METADATA_HEADER(StripButton, views::Button)

 public:
  StripButton(PressedCallback callback, Icon icon, std::u16string name)
      : views::Button(std::move(callback)), icon_(icon) {
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
    SetPreferredSize(gfx::Size(20, 20));
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    const gfx::RectF bounds(GetLocalBounds());
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(PageBar(dark));
      canvas->DrawRoundRect(bounds, 5, flags);
    }
    const gfx::PointF c = bounds.CenterPoint();
    PaintIcon(canvas, icon_, gfx::RectF(c.x() - 7, c.y() - 7, 14, 14),
              PageText(dark, /*primary=*/false));
  }

 private:
  const Icon icon_;
};

BEGIN_METADATA(SplitPageStrip, StripButton)
END_METADATA

SplitPageStrip::SplitPageStrip(BrowserView* browser_view,
                               views::WebView* contents_view)
    : browser_view_(browser_view), contents_view_(contents_view) {
  unsplit_ = AddChildView(std::make_unique<StripButton>(
      base::BindRepeating(&SplitPageStrip::EndSplit, base::Unretained(this),
                          /*keep_this=*/true),
      Icon::kUnsplit, Tr(u"Quitter le split")));
  remove_ = AddChildView(std::make_unique<StripButton>(
      base::BindRepeating(&SplitPageStrip::EndSplit, base::Unretained(this),
                          /*keep_this=*/false),
      Icon::kX, Tr(u"Retirer du split")));
  // "Quitter le split" shows on hover (opacity 0 otherwise, in the mockup).
  unsplit_->SetVisible(false);
  SetNotifyEnterExitOnChild(true);
  if (SpacesController* controller = Controller()) {
    controller_subscription_ = controller->RegisterOnChanged(
        base::BindRepeating(&SplitPageStrip::Refresh, base::Unretained(this)));
  }
}

SplitPageStrip::~SplitPageStrip() = default;

void SplitPageStrip::Update(bool active) {
  active_ = active;
  if (!controller_subscription_) {
    // The window's sidebar did not exist yet when the strip was made.
    if (SpacesController* controller = Controller()) {
      controller_subscription_ = controller->RegisterOnChanged(
          base::BindRepeating(&SplitPageStrip::Refresh,
                              base::Unretained(this)));
    }
  }
  Refresh();
}

tabs::TabInterface* SplitPageStrip::Tab() const {
  content::WebContents* contents = contents_view_->web_contents();
  return contents ? tabs::TabInterface::MaybeGetFromContents(contents)
                  : nullptr;
}

SpacesController* SplitPageStrip::Controller() const {
  return SpacesController::FromWindow(browser_view_->browser());
}

void SplitPageStrip::Refresh() {
  tabs::TabInterface* tab = Tab();
  if (!tab) {
    return;
  }
  favicon_ = TabUIHelper::From(tab)->GetFavicon();
  domain_ = DomainOf(tab->GetContents()->GetLastCommittedURL());
  SchedulePaint();
}

void SplitPageStrip::EndSplit(bool keep_this) {
  SpacesController* controller = Controller();
  tabs::TabInterface* tab = Tab();
  if (!controller || !tab) {
    return;
  }
  // Deletes this strip's split state: nothing of `this` used after.
  if (keep_this) {
    controller->Unsplit(tab);
    controller->ActivateTab(tab);
  } else {
    // This page leaves; the split goes on with the others, or a split of
    // 2 ends on the other page.
    controller->RemoveFromSplit(tab);
  }
}

void SplitPageStrip::Layout(PassKey) {
  // padding: 0 6px 0 12px; gap 8px.
  const int y = (height() - 1 - 20) / 2;
  remove_->SetBounds(width() - 6 - 20, y, 20, 20);
  unsplit_->SetBounds(remove_->x() - 8 - 20, y, 20, 20);
}

void SplitPageStrip::OnPaint(gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(this);
  // The page card's background, with its top corners.
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(dark ? tokens::kWebZoneDark : tokens::kWebZoneLight);
  const float r = tokens::WebZoneRadius();
  const SkVector radii[4] = {{r, r}, {r, r}, {0, 0}, {0, 0}};
  SkRRect card;
  card.setRectRadii(gfx::RectToSkRect(GetLocalBounds()), radii);
  canvas->DrawPath(SkPath::RRect(card), flags);
  // border-bottom: 1px solid var(--pgbar)
  canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1), PageBar(dark));

  const int cy = (height() - 1) / 2;
  const gfx::Rect icon(12, cy - 7, 14, 14);
  if (!favicon_.IsEmpty()) {
    canvas->DrawImageInt(
        favicon_.Rasterize(GetColorProvider()), 0, 0,
        favicon_.Size().width(), favicon_.Size().height(), icon.x(), icon.y(),
        icon.width(), icon.height(), /*filter=*/true);
  }
  const int text_x = icon.right() + 8;
  const int text_right = (unsplit_->GetVisible() ? unsplit_->x() : remove_->x()) - 8;
  canvas->DrawStringRectWithFlags(
      domain_, gfx::FontList().DeriveWithSizeDelta(-1),
      PageText(dark, /*primary=*/active_),
      gfx::Rect(text_x, 0, std::max(0, text_right - text_x), height() - 1),
      gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

void SplitPageStrip::OnMouseEntered(const ui::MouseEvent& event) {
  hovered_ = true;
  unsplit_->SetVisible(true);
  SchedulePaint();
}

void SplitPageStrip::OnMouseExited(const ui::MouseEvent& event) {
  hovered_ = false;
  unsplit_->SetVisible(false);
  SchedulePaint();
}

BEGIN_METADATA(SplitPageStrip)
END_METADATA

}  // namespace bro
