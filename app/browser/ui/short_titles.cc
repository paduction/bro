#include "bro/browser/ui/short_titles.h"

#include <algorithm>
#include <map>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/ai/title_cleaner.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/ai_mac.h"
#include "bro/browser/ui/apple_ai.h"
#include "chrome/browser/profiles/profile.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "url/gurl.h"

namespace bro {

namespace {

// Titles that change all the time (a timer's, a player's) never wait so long.
constexpr base::TimeDelta kStable = base::Seconds(3);
constexpr base::TimeDelta kBetween = base::Seconds(2);
constexpr int kMaxPerSite = 12;  // An hour.
constexpr size_t kMaxKept = 500;

// The titles that wait for the model, and its answers.
class Queue {
 public:
  static Queue& Get() {
    static base::NoDestructor<Queue> queue;
    return *queue;
  }

  // Its answer for `title`: empty when it had none to give; null: not asked.
  const std::u16string* Find(const std::u16string& title) const {
    const auto it = answers_.find(title);
    return it == answers_.end() ? nullptr : &it->second;
  }

  void Add(const std::string& key,
           const std::u16string& title,
           const std::string& site,
           base::OnceClosure ready) {
    const base::TimeTicks now = base::TimeTicks::Now();
    if (title == running_ || IsLowPowerMode() || !HasRoomFor(site, now)) {
      return;
    }
    Waiting& waiting = waiting_[key];
    if (waiting.title != title) {
      waiting.title = title;
      waiting.site = site;
      waiting.since = now;
    }
    waiting.ready = std::move(ready);
    if (!timer_.IsRunning() && running_.empty()) {
      timer_.Start(FROM_HERE, kStable,
                   base::BindOnce(&Queue::Next, base::Unretained(this)));
    }
  }

  // The row shows another title, or enough of it.
  void Remove(const std::string& key) { waiting_.erase(key); }

 private:
  struct Waiting {
    std::u16string title;
    std::string site;
    base::TimeTicks since;
    base::OnceClosure ready;
  };
  struct Site {
    base::TimeTicks since;
    int asked = 0;
  };

  bool HasRoomFor(const std::string& site, base::TimeTicks now) const {
    const auto it = sites_.find(site);
    return it == sites_.end() || it->second.asked < kMaxPerSite ||
           now - it->second.since > base::Hours(1);
  }

  void Next() {
    const auto oldest =
        std::ranges::min_element(waiting_, {}, [](const auto& entry) {
          return entry.second.since;
        });
    if (oldest == waiting_.end()) {
      return;
    }
    const base::TimeTicks now = base::TimeTicks::Now();
    if (const base::TimeDelta left = oldest->second.since + kStable - now;
        left.is_positive()) {
      timer_.Start(FROM_HERE, left,
                   base::BindOnce(&Queue::Next, base::Unretained(this)));
      return;
    }
    Waiting waiting = std::move(oldest->second);
    waiting_.erase(oldest);
    if (Find(waiting.title) || !HasRoomFor(waiting.site, now)) {
      // Another row's, answered meanwhile.
      std::move(waiting.ready).Run();
      timer_.Start(FROM_HERE, base::TimeDelta(),
                   base::BindOnce(&Queue::Next, base::Unretained(this)));
      return;
    }
    if (sites_.size() > kMaxKept) {
      sites_.clear();
    }
    Site& site = sites_[waiting.site];
    if (now - site.since > base::Hours(1)) {
      site = {.since = now};
    }
    ++site.asked;
    running_ = waiting.title;
    ai::ShortenTitle(waiting.title, waiting.site,
                     base::BindOnce(&Queue::OnAnswer, base::Unretained(this),
                                    std::move(waiting.ready)));
  }

  void OnAnswer(base::OnceClosure ready, std::u16string answer) {
    if (answers_.size() >= kMaxKept) {
      answers_.clear();
    }
    answers_[std::exchange(running_, std::u16string())] = std::move(answer);
    if (!waiting_.empty()) {
      timer_.Start(FROM_HERE, kBetween,
                   base::BindOnce(&Queue::Next, base::Unretained(this)));
    }
    std::move(ready).Run();
  }

  std::map<std::string, Waiting> waiting_;
  std::map<std::u16string, std::u16string> answers_;
  std::map<std::string, Site> sites_;
  std::u16string running_;
  base::OneShotTimer timer_;
};

bool Fits(const std::u16string& title, int room) {
  return gfx::Canvas::GetStringWidth(title, gfx::FontList()) <= room;
}

}  // namespace

std::u16string ShortTitleFor(Profile* profile,
                             const std::string& key,
                             const GURL& url,
                             const std::u16string& title,
                             int room,
                             base::OnceClosure ready) {
  if (!profile || profile->IsOffTheRecord() || room <= 0 ||
      !url.SchemeIsHTTPOrHTTPS() ||
      !ai::IsFeatureOn(profile->GetPrefs(), spaces::kAiShortTitlesPref)) {
    return title;
  }
  if (Fits(title, room)) {
    Queue::Get().Remove(key);
    return title;
  }
  // Its count ("(3) ") stays before it, and is no new title.
  const auto [count, rest] = ai::SplitTitleCount(title);
  const std::u16string clean = ai::RemoveSiteName(rest, url);
  const std::u16string shown = base::StrCat({count, clean});
  if (!ai::KnownAvailable() || !ai::CanShortenTitle(clean) ||
      Fits(shown, room)) {
    Queue::Get().Remove(key);
    return shown;
  }
  // Its own beginning is better than the model's words, and is there at once.
  if (const std::u16string first = base::StrCat({count, ai::FirstPart(clean)});
      first.size() > count.size() && Fits(first, room)) {
    Queue::Get().Remove(key);
    return first;
  }
  if (const std::u16string* answer = Queue::Get().Find(clean)) {
    Queue::Get().Remove(key);
    return answer->empty() ? shown : base::StrCat({count, *answer});
  }
  Queue::Get().Add(key, clean, std::string(url.host()), std::move(ready));
  return shown;
}

}  // namespace bro
