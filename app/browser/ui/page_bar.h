#ifndef BRO_BROWSER_UI_PAGE_BAR_H_
#define BRO_BROWSER_UI_PAGE_BAR_H_

#include <memory>
#include <string>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "bro/browser/ui/sidebar_header.h"
#include "bro/browser/ui/sidebar_state.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/metadata/metadata_header_macros.h"

class BrowserView;
class GURL;
class PrefService;

namespace tabs {
class TabInterface;
}

namespace ui {
class Event;
}

namespace views {
class WebView;
}

namespace bro {

class SidebarView;
class SpacesController;
class SplitPageStrip;

// The bar on top of each page, in its card (docs/BARRE-ADRESSE.md, like
// Arc's): back, forward and reload on the left (after the sidebar's button
// while the sidebar is hidden), the site's name in the middle, the extensions
// and the site's settings on the right, after the mini player's button while
// the page has a video. In a split, every page has its own,
// which acts on its page.
//
// The active page's bar borrows Chromium's location bar and extensions
// (SidebarHeader::LendTo()): the location bar lies over the address, showing
// only its warnings, permission chips and page actions (kAddressOverlayKey),
// so that they and their bubbles keep working; the bar draws the address.
//
// Hidden by the user (⇧⌘D, kPageToolbarPref), the address is back in the
// sidebar, and a split's pages have their small strip (SplitPageStrip).
class PageBar : public SplitStrip,
                public SidebarHeader::Borrower,
                public content::WebContentsObserver {
  METADATA_HEADER(PageBar, SplitStrip)

 public:
  PageBar(BrowserView* browser_view, views::WebView* contents_view);
  PageBar(const PageBar&) = delete;
  PageBar& operator=(const PageBar&) = delete;
  ~PageBar() override;

  // The factory registered with SetSplitStripFactory().
  static std::unique_ptr<SplitStrip> Create(BrowserView* browser_view,
                                            views::WebView* contents_view);

  // The shown bar of the window's active page, or null.
  static PageBar* ActiveIn(BrowserView* browser_view);

  // The command bar, over the address, with the page's (⌘L, a click).
  void EditAddress();
  void ShowSiteSettings();
  views::View* site_button() { return site_; }

  // SplitStrip:
  void Update(bool in_split, bool active) override;
  bool IsPositionInWindowCaption(const gfx::Point& point) const override;

  // SidebarHeader::Borrower:
  views::View* address_host() override;
  views::View* extensions_host() override;
  void OnLoanChanged() override;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;
  void ChildPreferredSizeChanged(views::View* child) override;

  // content::WebContentsObserver:
  void DidStartLoading() override;
  void DidStopLoading() override;
  void NavigationEntryCommitted(
      const content::LoadCommittedDetails& details) override;
  void DidChangeVisibleSecurityState() override;
  void DidToggleFullscreenModeForTab(bool entered_fullscreen,
                                     bool will_cause_resize) override;

 private:
  class Address;
  class ExtensionsHost;
  class LoanHost;
  enum class Mode { kHidden, kSplitStrip, kBar };

  Mode WantedMode() const;
  void Refresh();
  void OnAttached(views::WebView* contents_view);
  SidebarView* Sidebar() const;
  // Whether this page is the one at the window's top left corner.
  bool IsFirstPage() const;
  SpacesController* Controller() const;
  tabs::TabInterface* Tab() const;
  SkColor Accent() const;
  // Makes the page the window's active one (the commands act on it).
  void Activate();
  void Navigate(int offset, const ui::Event& event);
  void Reload(const ui::Event& event);
  // The pages before (or after) this one, under `button`.
  void ShowPages(views::View* button, bool back);
  void EndSplit(bool keep_this);
  void RunDevCommand(int command_id);

  const raw_ptr<BrowserView> browser_view_;
  const raw_ptr<views::WebView> contents_view_;
  Mode mode_ = Mode::kHidden;
  bool in_split_ = false;
  bool active_ = false;
  bool dev_mode_ = false;
  base::WeakPtr<SidebarHeader> lender_;

  raw_ptr<SplitPageStrip> strip_ = nullptr;
  raw_ptr<views::View> sidebar_button_ = nullptr;
  raw_ptr<views::View> back_ = nullptr;
  raw_ptr<views::View> forward_ = nullptr;
  raw_ptr<views::View> reload_ = nullptr;
  raw_ptr<Address> address_ = nullptr;
  raw_ptr<LoanHost> address_host_ = nullptr;
  raw_ptr<views::View> copy_ = nullptr;
  raw_ptr<views::View> capture_ = nullptr;
  raw_ptr<views::View> inspect_ = nullptr;
  raw_ptr<views::View> dev_tools_ = nullptr;
  raw_ptr<ExtensionsHost> extensions_host_ = nullptr;
  raw_ptr<views::View> pip_ = nullptr;
  raw_ptr<views::View> site_ = nullptr;
  raw_ptr<views::View> unsplit_ = nullptr;
  raw_ptr<views::View> remove_ = nullptr;

  base::CallbackListSubscription attached_subscription_;
  base::CallbackListSubscription controller_subscription_;
  // The page's video comes, goes, or changes place (video_pip.h).
  base::CallbackListSubscription video_subscription_;
  PrefChangeRegistrar prefs_;
  base::WeakPtrFactory<PageBar> weak_factory_{this};
};

// The developer mode of a site (Arc's, ⌃D): its bar shows the whole address
// and the developer's tools. On by default on this computer's own pages
// (localhost), else where the user turned it on (kDevModeSitesPref).
bool HasDevMode(const GURL& url);
bool IsDevModeOn(PrefService* prefs, const GURL& url);
void SetDevMode(PrefService* prefs, const GURL& url, bool on);

}  // namespace bro

#endif  // BRO_BROWSER_UI_PAGE_BAR_H_
