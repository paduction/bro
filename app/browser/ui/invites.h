#ifndef BRO_BROWSER_UI_INVITES_H_
#define BRO_BROWSER_UI_INVITES_H_

#include <memory>
#include <optional>
#include <string>

#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile_observer.h"

class GURL;
class PrefService;
class Profile;

namespace content {
class WebContents;
}

namespace network {
class SimpleURLLoader;
}

namespace views {
class View;
}

namespace bro {

// Sharing Bro unlocks some of its icons (app_icon.h): one installation from
// the user's link, and they are theirs for good.
//
// The link, https://browith.me/i/CODE, holds a code drawn here at random.
// Bro sends no message itself: macOS's share menu does, with the app the user
// picks. The site's page (site/static/invitation.php) downloads Bro under a
// name that holds the code; the new Bro reads it at its first launch, in the
// name of the disk image it was installed from, still open then (macOS no
// longer keeps the address a file came from), or when the link is opened in it
// within two weeks. It tells the site once (site/static/invite.php): the
// code, and a random number of its own, nothing else. The Bro that shared
// asks the site for the count, once a day, until it is unlocked.
class Invites : public ProfileObserver {
 public:
  // Installations needed for the icons.
  static constexpr int kForIcons = 1;

  // Once per profile; none for private windows. At the very first launch
  // (before the onboarding is marked as seen), looks for an invitation.
  static void EnsureForProfile(Profile* profile);
  static Invites* ForProfile(Profile* profile);

  Invites(const Invites&) = delete;
  Invites& operator=(const Invites&) = delete;
  ~Invites() override;

  static bool IconsUnlocked(const PrefService* prefs);

  // macOS's share menu at `anchor`, with a few words and the link.
  void Share(views::View* anchor);
  // Asks the site whether someone installed Bro (the settings show it).
  void Refresh();

  // A link opened in this Bro: if it is an invitation's, and this Bro is new
  // and not invited yet, it counts. WatchTab(): the links of a tab, while
  // one may still count.
  void OnLinkOpened(const GURL& url);
  void WatchTab(content::WebContents* contents);

  // What to tell the user, once (sidebar_view.cc): the icons are unlocked, or
  // the invitation was recognized.
  enum class News { kNone = 0, kUnlocked = 1, kRecognized = 2 };
  News news() const;
  void NewsShown();

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  class TabWatcher;

  explicit Invites(Profile* profile);

  PrefService* prefs() const;
  // New enough to be someone's invitation, and none was recognized.
  bool MayBeInvited() const;
  void Accept(const std::string& code);
  // What is left to tell or to ask; nothing most of the time.
  void Update();
  void Tell();
  void OnTold(std::optional<std::string> body);
  void Ask();
  void OnCount(std::optional<std::string> body);

  const raw_ptr<Profile> profile_;
  std::unique_ptr<network::SimpleURLLoader> telling_;
  std::unique_ptr<network::SimpleURLLoader> asking_;
  base::TimeTicks asked_;
  base::OneShotTimer first_;
  base::RepeatingTimer daily_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
  base::WeakPtrFactory<Invites> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_INVITES_H_
