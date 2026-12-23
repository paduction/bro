#include "bro/browser/ui/webkit_hosts.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/sidebar_state.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"

namespace bro {

// Holds a WebKit page over its tab's page: contents_view()'s bounds, not the
// card's, which also has the strip and the address bar above the page.
class WebKitHosts::Host : public views::NativeViewHost,
                          public views::ViewObserver {
  METADATA_HEADER(Host, views::NativeViewHost)

 public:
  Host() {
    // ContentsContainerView's layout doesn't know this view.
    SetProperty(views::kViewIgnoredByLayoutKey, true);
  }
  Host(const Host&) = delete;
  Host& operator=(const Host&) = delete;
  ~Host() override = default;

  void Show(webkit::WebKitPage* page,
            ContentsWebView* under,
            views::View* region) {
    page_ = page->GetWeakPtr();
    gone_ = page->RegisterOnGone(
        base::BindOnce(&Host::Remove, base::Unretained(this)));
    Attach(page->view());
    under_.Observe(under);
    region_.Observe(region);
    Fit();
    // The tab's empty page has the focus when the window's page does.
    if (under->HasFocus()) {
      page->Focus();
    }
  }
  webkit::WebKitPage* page() { return page_.get(); }

  // Deletes this.
  void Remove() {
    gone_ = {};
    if (native_view()) {
      Detach();
    }
    under_.Reset();
    region_.Reset();
    parent()->RemoveChildViewT(this);
  }

  void Fit() {
    if (!page_ || !under_.IsObserving()) {
      return;
    }
    auto* under = static_cast<ContentsWebView*>(under_.GetSource());
    gfx::Rect bounds = under->bounds();
    int covered = 0;
    if (region_.IsObserving() &&
        SidebarFloatAmount(region_.GetSource()) > 0) {
      covered = std::clamp(region_.GetSource()->GetBoundsInScreen().right() -
                               under->GetBoundsInScreen().x(),
                           0, bounds.width());
    }
    bounds.set_x(bounds.x() + covered);
    bounds.set_width(bounds.width() - covered);
    SetBoundsRect(bounds);
    page_->Fit(under->GetBackgroundRadii(), covered);
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed) override { Fit(); }
  void OnViewPropertyChanged(views::View* observed,
                             const void* key,
                             int64_t old_value) override {
    if (key == kSidebarFloatKey) {
      Fit();
    }
  }
  void OnViewFocused(views::View* observed) override {
    if (observed != under_.GetSource()) {
      return;
    }
    // Once Chromium has put the focus in the empty page.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&webkit::WebKitPage::Focus, page_));
  }
  void OnViewIsDeleting(views::View* observed) override {
    if (under_.IsObservingSource(observed)) {
      under_.Reset();
    } else {
      region_.Reset();
    }
  }

  base::WeakPtr<Host> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

 private:
  base::WeakPtr<webkit::WebKitPage> page_;
  base::CallbackListSubscription gone_;
  base::ScopedObservation<views::View, views::ViewObserver> under_{this};
  base::ScopedObservation<views::View, views::ViewObserver> region_{this};
  base::WeakPtrFactory<Host> weak_factory_{this};
};

BEGIN_METADATA(WebKitHosts, Host)
END_METADATA

// The whole page goes with its video in the mini player: when the user sent
// it there with the tab in sight, this says so in its place. A click brings
// it back.
class WebKitHosts::Away : public views::Button {
  METADATA_HEADER(Away, views::Button)

 public:
  Away()
      : views::Button(base::BindRepeating([] {
          // Deletes this, later (Update()).
          PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
        })) {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    GetViewAccessibility().SetName(Tr(u"Remettre la vidéo dans la page"));
    SetInstallFocusRingOnFocus(false);
  }
  Away(const Away&) = delete;
  Away& operator=(const Away&) = delete;
  ~Away() override = default;

  void Show(ContentsWebView* under) {
    place_ = std::make_unique<Place>(this, under);
    Fit(under);
  }

  void Remove() {
    place_.reset();
    parent()->RemoveChildViewT(this);
  }

  void Fit(ContentsWebView* under) {
    SetBoundsRect(under->bounds());
    layer()->SetRoundedCornerRadius(under->GetBackgroundRadii());
  }

  // views::Button:
  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    SchedulePaint();
  }
  void OnThemeChanged() override {
    views::Button::OnThemeChanged();
    SchedulePaint();
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark =
        GetColorProvider() &&
        color_utils::IsDark(GetColorProvider()->GetColor(ui::kColorSysSurface));
    canvas->DrawColor(dark ? SkColorSetRGB(0x1C, 0x1C, 0x1E)
                           : SkColorSetRGB(0xF5, 0xF5, 0xF7));
    const bool lit = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    const SkColor text =
        dark ? tokens::kTextDark : tokens::kTextLight;
    const SkColor quiet =
        dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
    const int middle = height() / 2;
    constexpr float kIcon = 32;
    PaintIcon(canvas, Icon::kPip,
              gfx::RectF((width() - kIcon) / 2, middle - 54, kIcon, kIcon),
              lit ? text : quiet);
    const gfx::FontList font;
    canvas->DrawStringRectWithFlags(
        Tr(u"La vidéo est dans le mini lecteur"),
        font.DeriveWithSizeDelta(2).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD),
        text, gfx::Rect(0, middle - 8, width(), 22),
        gfx::Canvas::TEXT_ALIGN_CENTER);
    canvas->DrawStringRectWithFlags(
        Tr(u"Cliquer pour la remettre ici"), font, lit ? text : quiet,
        gfx::Rect(0, middle + 18, width(), 20),
        gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  base::WeakPtr<Away> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

 private:
  // Follows the page's bounds (views::Button already observes views).
  class Place : public views::ViewObserver {
   public:
    Place(Away* away, ContentsWebView* under) : away_(away) {
      under_.Observe(under);
    }
    void OnViewBoundsChanged(views::View* observed) override {
      away_->Fit(static_cast<ContentsWebView*>(observed));
    }
    void OnViewIsDeleting(views::View* observed) override { under_.Reset(); }

   private:
    const raw_ptr<Away> away_;
    base::ScopedObservation<views::View, views::ViewObserver> under_{this};
  };

  std::unique_ptr<Place> place_;
  base::WeakPtrFactory<Away> weak_factory_{this};
};

BEGIN_METADATA(WebKitHosts, Away)
END_METADATA

namespace {

// For the sidebar's pinned sites and favorites, which read the profile's.
void KeepIcon(content::WebContents* contents,
              const GURL& icon_url,
              const gfx::Image& icon) {
  Profile* profile =
      Profile::FromBrowserContext(contents->GetBrowserContext());
  if (profile->IsOffTheRecord()) {
    return;
  }
  if (favicon::FaviconService* service =
          FaviconServiceFactory::GetForProfile(
              profile, ServiceAccessType::EXPLICIT_ACCESS)) {
    service->SetOnDemandFavicons(contents->GetLastCommittedURL(), icon_url,
                                 favicon_base::IconType::kFavicon, icon,
                                 base::DoNothing());
  }
}

}  // namespace

WebKitHosts::WebKitHosts(BrowserView* browser_view,
                         SpacesController* controller,
                         views::View* region)
    : browser_view_(browser_view), region_(region) {
  webkit::WebKitPage::SetIconStore(base::BindRepeating(&KeepIcon));
  // The window's pages settle after the change is told.
  const auto soon = base::BindRepeating(&WebKitHosts::UpdateSoon,
                                        weak_factory_.GetWeakPtr());
  subscriptions_.push_back(controller->RegisterOnChanged(soon));
  subscriptions_.push_back(webkit::WebKitPage::RegisterOnChanged(
      base::BindRepeating(&WebKitHosts::Update, weak_factory_.GetWeakPtr())));
}

WebKitHosts::~WebKitHosts() {
  for (const base::WeakPtr<Host>& host : hosts_) {
    if (host) {
      host->Remove();
    }
  }
  for (const base::WeakPtr<Away>& away : aways_) {
    if (away) {
      away->Remove();
    }
  }
}

void WebKitHosts::UpdateSoon() {
  if (soon_) {
    return;
  }
  soon_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&WebKitHosts::Update, weak_factory_.GetWeakPtr()));
}

void WebKitHosts::TakeBack(base::WeakPtr<webkit::WebKitPage> page) {
  if (!page || !page->floating() || page->floats_by_hand() ||
      !browser_view_->multi_contents_view()) {
    return;
  }
  for (ContentsContainerView* card :
       browser_view_->multi_contents_view()->contents_container_views()) {
    if (card->GetVisible() &&
        card->contents_view()->web_contents() == page->web_contents()) {
      PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
      return;
    }
  }
}

void WebKitHosts::Update() {
  soon_ = false;
  std::erase_if(hosts_, [](const auto& host) { return !host; });
  std::erase_if(aways_, [](const auto& away) { return !away; });
  if (!browser_view_->multi_contents_view()) {
    return;
  }
  for (ContentsContainerView* card :
       browser_view_->multi_contents_view()->contents_container_views()) {
    ContentsWebView* under = card->contents_view();
    content::WebContents* contents =
        card->GetVisible() ? under->web_contents() : nullptr;
    webkit::WebKitPage* page =
        contents ? webkit::WebKitPage::FromWebContents(contents) : nullptr;
    const bool by_hand = page && page->floating() && page->floats_by_hand();
    if (page && page->floating()) {
      // Being left, or shown again without its tab being the active one (a
      // split): then its video comes back.
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&WebKitHosts::TakeBack, weak_factory_.GetWeakPtr(),
                         page->GetWeakPtr()),
          base::Milliseconds(300));
      page = nullptr;
    }
    if (page && !page->shown()) {
      page = nullptr;
    }
    auto away = std::ranges::find_if(aways_, [&](const auto& away) {
      return away && away->parent() == card;
    });
    if (away == aways_.end() && by_hand) {
      Away* view = card->AddChildViewAt(std::make_unique<Away>(),
                                        card->GetIndexOf(under).value() + 1);
      aways_.push_back(view->GetWeakPtr());
      view->Show(under);
    } else if (away != aways_.end() && !by_hand) {
      (*away)->Remove();
    }
    auto found = std::ranges::find_if(hosts_, [&](const auto& host) {
      return host && host->parent() == card;
    });
    Host* host = found == hosts_.end() ? nullptr : found->get();
    if (host && host->page() != page) {
      host->Remove();
      host = nullptr;
    }
    if (!page) {
      continue;
    }
    // A page that plays is not put to sleep to save memory.
    if (auto* lifecycle =
            resource_coordinator::TabLifecycleUnitExternal::FromWebContents(
                contents)) {
      lifecycle->SetAutoDiscardable(!page->IsPlaying());
    }
    if (host) {
      host->Fit();
      continue;
    }
    // In another card until now (a split changing).
    for (const base::WeakPtr<Host>& other : hosts_) {
      if (other && other->page() == page) {
        other->Remove();
      }
    }
    // Right above the page: ContentsContainerView wants its capture border to
    // stay last.
    host = card->AddChildViewAt(
        std::make_unique<Host>(),
        card->GetIndexOf(under).value() + 1);
    hosts_.push_back(host->GetWeakPtr());
    host->Show(page, under, region_);
  }
}

}  // namespace bro
