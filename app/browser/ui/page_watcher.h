#ifndef BRO_BROWSER_UI_PAGE_WATCHER_H_
#define BRO_BROWSER_UI_PAGE_WATCHER_H_

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/wall_clock_timer.h"
#include "bro/browser/ai/page_watch.h"
#include "bro/browser/ui/page_fetcher.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

namespace bro {

// "Me prévenir si la page change" (spaces::kPageWatchPref): pages looked at
// every hour, 6 hours or day; when what the user waits for changed, a macOS
// notification says what, and opens the page.
//
// A page is read as a visitor without an account would (page_fetcher.h): a
// look the user is not there for must not act in their name nor keep their
// sessions alive. A page that asks to sign in is therefore not watched, and
// the user is told (Added::kSignIn); so is one that shows nothing without its
// scripts.
//
// Its text is compared first (ai/page_watch.h); only when it changed does
// Apple's model say whether it matters, or the words of the request without
// it. One page at a time; no timer without a page to look at; later in low
// power mode and during a focus session.
class PageWatcher : public ProfileObserver {
 public:
  // Once per profile; none for private windows.
  static void EnsureForProfile(Profile* profile);
  static PageWatcher* ForProfile(Profile* profile);

  PageWatcher(const PageWatcher&) = delete;
  PageWatcher& operator=(const PageWatcher&) = delete;
  ~PageWatcher() override;

  bool IsEnabled() const;
  std::vector<ai::PageWatch> watches() const;
  bool IsWatched(const GURL& url) const;

  enum class Added {
    kYes,
    kFull,         // kMaxPageWatches already.
    kRefused,      // Not an address Bro reads by itself.
    kUnreachable,
    kSignIn,
    kNoText,
  };
  // Looks at the page once, then watches it if it can be (in place of a
  // watch of the same page).
  void Add(const GURL& url,
           const std::u16string& title,
           const std::u16string& interest,
           int every_hours,
           base::OnceCallback<void(Added)> done);
  // Resumed, a stopped one is looked at again soon.
  void SetPaused(const std::string& id, bool paused);
  void Remove(const std::string& id);

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

 private:
  explicit PageWatcher(Profile* profile);

  void Save(const std::vector<ai::PageWatch>& watches);
  // Changes the watch `id` as saved now, if it is still there.
  void Change(const std::string& id,
              base::FunctionRef<void(ai::PageWatch&)> change);
  base::FilePath TextPath(const std::string& id) const;

  void Schedule();
  void LookAtNext();
  void OnPage(std::string id, PageFetcher::Page page);
  void OnCompared(std::string id, ai::TextChange change);
  void OnDescribed(std::string id,
                   ai::TextChange change,
                   bool answered,
                   bool matches,
                   std::u16string text);
  void Notify(const ai::PageWatch& watch, const std::u16string& text);
  void OnFirstPage(ai::PageWatch watch,
                   base::OnceCallback<void(Added)> done,
                   PageFetcher::Page page);

  const raw_ptr<Profile> profile_;
  PrefChangeRegistrar registrar_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
  // Not before: the start is busy enough.
  const base::Time first_look_;
  base::WallClockTimer timer_;
  // The look in progress, and the one of a page being added.
  std::unique_ptr<PageFetcher> fetcher_;
  bool looking_ = false;
  std::unique_ptr<PageFetcher> first_fetcher_;
  // The texts' files, one task after the other.
  const scoped_refptr<base::SequencedTaskRunner> files_;
  base::WeakPtrFactory<PageWatcher> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_PAGE_WATCHER_H_
