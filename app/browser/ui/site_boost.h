#ifndef BRO_BROWSER_UI_SITE_BOOST_H_
#define BRO_BROWSER_UI_SITE_BOOST_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "bro/boosts/mojom/boosts.mojom.h"
#include "bro/browser/boosts/boost_rules.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "mojo/public/cpp/bindings/associated_remote.h"

class Profile;

namespace bro {

// Applies the Boosts (//bro/browser/boosts) in a tab's pages: each frame's
// renderer (//bro/renderer/boosts) is told what its document looks like just
// before it commits, so that the site's own look never shows. Nothing is sent
// for a site without a Boost.
//
// A private tab shows the Boosts too, but cannot change them.
//
// Attached to each tab (SpacesController).
class SiteBoost : public content::WebContentsObserver,
                  public content::WebContentsUserData<SiteBoost> {
 public:
  SiteBoost(const SiteBoost&) = delete;
  SiteBoost& operator=(const SiteBoost&) = delete;
  ~SiteBoost() override;

  // The site whose Boost the user may change from `contents`, or empty: Bro's
  // pages, the Chrome Web Store, error pages, private tabs, and the players
  // shown by WebKit (bro/browser/webkit), which Bro cannot style.
  static std::string EditableSite(content::WebContents* contents);

  // `site`'s Boost; one that changes nothing if it has none.
  static boosts::Boost Of(Profile* profile, std::string_view site);
  // Keeps it and shows it in every tab of the site. False if there are too
  // many already.
  static bool Save(Profile* profile,
                   std::string_view site,
                   const boosts::Boost& boost);

  // Shows `boost` in this tab only, without keeping it (a slider dragged),
  // until Save() or another page.
  void Preview(const boosts::Boost& boost);

  // "Masquer des éléments": the user points at what to hide in the page
  // (boost_zap_script.h). `done` runs once they say it is over, not if the
  // page goes away.
  void StartZap(base::OnceClosure done);

 private:
  friend class content::WebContentsUserData<SiteBoost>;
  explicit SiteBoost(content::WebContents* contents);

  // content::WebContentsObserver:
  void ReadyToCommitNavigation(content::NavigationHandle* handle) override;
  void DidFinishNavigation(content::NavigationHandle* handle) override;
  void OnColorProviderChanged() override;

  Profile* profile() const;
  std::optional<boosts::Boost> BoostFor(const std::string& site) const;
  // Tells every frame of the page what it looks like now.
  void Refresh();
  void RefreshLater();

  void OnZapped(const std::optional<std::string>& said);
  // `message`: what the page's small bar says.
  void ContinueZap(const std::u16string& message);
  void RunZap(const std::string& script);

  std::optional<boosts::Boost> preview_;
  // A page of this tab had a Boost: some of it is kept by its renderer, whose
  // next pages must be told that they have none.
  bool used_ = false;

  // While the user hides elements: their site, and those hidden since the
  // start, in order.
  std::string zap_site_;
  std::vector<std::string> zapped_;
  base::OnceClosure zap_done_;
  mojo::AssociatedRemote<boosts::mojom::BoostAgent> zap_agent_;

  base::WeakPtrFactory<SiteBoost> weak_factory_{this};
  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SITE_BOOST_H_
