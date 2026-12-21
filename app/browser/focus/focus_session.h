#ifndef BRO_BROWSER_FOCUS_FOCUS_SESSION_H_
#define BRO_BROWSER_FOCUS_FOCUS_SESSION_H_

#include <map>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

class GURL;
class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::focus {

// The focus mode, for the whole browser: a work period (25 or 50 minutes,
// the Pomodoro way, or without a timer), then a break (5 minutes, 15 after
// the fourth period; 10 and 30 for 50 minutes), then it waits for the user
// to go on. While it works, the windows show only their page, the sites'
// notifications are held until it ends, the tabs not shown freeze sooner,
// and the distracting sites (a list in the Réglages de Bro) show a page that
// lets them open for 5 minutes.
enum class Phase {
  kOff,
  kFocus,
  // The break: everything as usual, the timer runs.
  kBreak,
  // The break is over: as usual, until the user goes on or stops.
  kBreakOver,
};

// Settings (profile prefs).
inline constexpr char kMinutesPref[] = "bro.focus.minutes";  // 0: no timer.
inline constexpr char kBlockPref[] = "bro.focus.block";
inline constexpr char kSitesPref[] = "bro.focus.sites";
inline constexpr int kDefaultMinutes = 25;
// A blocked site opened anyway stays open this long.
inline constexpr base::TimeDelta kPass = base::Minutes(5);

void RegisterFocusPrefs(user_prefs::PrefRegistrySyncable* registry);
// The sites blocked when the user has not chosen: social networks, video,
// news.
std::vector<std::string> DefaultSites();
std::vector<std::string> BlockedSites(PrefService* prefs);
void SetBlockedSites(PrefService* prefs, const std::vector<std::string>& sites);

class Session {
 public:
  static Session& Get();

  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  Phase phase() const { return phase_; }
  bool IsFocusing() const { return phase_ == Phase::kFocus; }
  // A timer runs (a timed focus or a break).
  bool IsTimed() const;
  base::TimeDelta Remaining() const;
  // Work periods finished since Bro started.
  int completed() const { return completed_; }

  // A work period of `minutes` (0: no timer); again after a break.
  void Start(int minutes);
  void Stop();
  // Ends the break now: the next work period starts.
  void SkipBreak();
  void AddTime(base::TimeDelta time);

  // Changes of phase (each window updates itself; the countdown it draws
  // follows Remaining()).
  base::CallbackListSubscription AddObserver(base::RepeatingClosure callback);
  // A work period just ended (each window plays its chime once).
  base::CallbackListSubscription AddPeriodEndObserver(
      base::RepeatingClosure callback);

  // Development aid: --bro-focus-minute=S makes a minute last S seconds.
  static base::TimeDelta Minute();

  // Whether `url` is to be blocked now with `prefs`' list.
  bool ShouldBlock(PrefService* prefs, const GURL& url) const;
  // Opens `host` for kPass.
  void AllowFor(const std::string& host);

 private:
  Session();
  ~Session();
  friend class base::NoDestructor<Session>;

  void SetPhase(Phase phase, base::TimeDelta length);
  void OnTimer();

  Phase phase_ = Phase::kOff;
  int minutes_ = kDefaultMinutes;
  base::Time end_;
  int completed_ = 0;
  base::OneShotTimer timer_;
  std::map<std::string, base::Time> passes_;
  base::RepeatingClosureList observers_;
  base::RepeatingClosureList period_end_observers_;
};

}  // namespace bro::focus

#endif  // BRO_BROWSER_FOCUS_FOCUS_SESSION_H_
