#include "bro/browser/ui/page_watcher.h"

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "bro/browser/ai/link_safety.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/ai_mac.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/browser/notifications/notification_display_service_impl.h"
#include "chrome/browser/notifications/notification_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "components/prefs/pref_service.h"
#include "ui/base/models/image_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/message_center/public/cpp/notification.h"
#include "ui/message_center/public/cpp/notifier_id.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr base::TimeDelta kFirstLook = base::Minutes(1);
// Between two looks, when several pages are due; and after a wake, the time
// for the network to come back.
constexpr base::TimeDelta kBetween = base::Seconds(20);
// In low power mode or a focus session: asked again then.
constexpr base::TimeDelta kLater = base::Minutes(30);
constexpr size_t kMaxInterest = 200;
constexpr size_t kMaxNews = 200;

constexpr char kTextsDir[] = "Bro Watches";
constexpr char kNotificationPrefix[] = "bro-watch:";
constexpr char kNotifier[] = "bro.page_watch";
// Of Chromium's types shown by macOS, one it uses on Android only: its
// handler is free for Bro's (without a patch to add a type).
constexpr NotificationHandler::Type kNotificationType =
    NotificationHandler::Type::EXTENSION_REQUEST;

std::map<Profile*, std::unique_ptr<PageWatcher>>& Watchers() {
  static base::NoDestructor<std::map<Profile*, std::unique_ptr<PageWatcher>>>
      watchers;
  return *watchers;
}

// A click on the notification opens the page, even after a restart.
class WatchNotificationHandler : public NotificationHandler {
 public:
  void OnClick(Profile* profile,
               const GURL& origin,
               const std::string& notification_id,
               const std::optional<int>& action_index,
               const std::optional<std::u16string>& reply,
               base::OnceClosure completed_closure) override {
    if (PageWatcher* watcher = PageWatcher::ForProfile(profile)) {
      for (const ai::PageWatch& watch : watcher->watches()) {
        if (notification_id == kNotificationPrefix + watch.id) {
          NavigateParams params(profile, watch.url, ui::PAGE_TRANSITION_LINK);
          params.disposition = WindowOpenDisposition::kNewForegroundTab;
          params.window_action = NavigateParams::WindowAction::kShowWindow;
          Navigate(&params);
          break;
        }
      }
    }
    std::move(completed_closure).Run();
  }
};

// Writes the page's text of now, and says what changed since the last one
// (nothing, when there was none). On `files_`.
ai::TextChange CompareAndStore(base::FilePath path, std::string text) {
  std::string before;
  const bool known = base::ReadFileToString(path, &before);
  base::CreateDirectory(path.DirName());
  base::WriteFile(path, text);
  return known ? ai::CompareTexts(before, text) : ai::TextChange();
}

std::u16string FirstLine(const std::string& text) {
  std::u16string line = base::UTF8ToUTF16(text.substr(0, text.find('\n')));
  if (line.size() > 120) {
    line.resize(120);
    line += u"…";
  }
  return line;
}

}  // namespace

// static
void PageWatcher::EnsureForProfile(Profile* profile) {
  if (profile && !profile->IsOffTheRecord() && !Watchers().contains(profile)) {
    Watchers()[profile] = base::WrapUnique(new PageWatcher(profile));
  }
}

// static
PageWatcher* PageWatcher::ForProfile(Profile* profile) {
  const auto it = Watchers().find(profile);
  return it == Watchers().end() ? nullptr : it->second.get();
}

PageWatcher::PageWatcher(Profile* profile)
    : profile_(profile),
      first_look_(base::Time::Now() + kFirstLook),
      files_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  observation_.Observe(profile);
  if (NotificationDisplayServiceImpl* service =
          NotificationDisplayServiceImpl::GetForProfile(profile);
      service && !service->GetNotificationHandler(kNotificationType)) {
    service->AddNotificationHandler(
        kNotificationType, std::make_unique<WatchNotificationHandler>());
  }
  registrar_.Init(profile->GetPrefs());
  for (const char* pref : {spaces::kPageWatchPref, spaces::kPageWatchesPref}) {
    registrar_.Add(pref, base::BindRepeating(&PageWatcher::Schedule,
                                             base::Unretained(this)));
  }
  Schedule();
}

PageWatcher::~PageWatcher() = default;

void PageWatcher::OnProfileWillBeDestroyed(Profile* profile) {
  Watchers().erase(profile);  // Deletes this.
}

bool PageWatcher::IsEnabled() const {
  return profile_->GetPrefs()->GetBoolean(spaces::kPageWatchPref);
}

std::vector<ai::PageWatch> PageWatcher::watches() const {
  return ai::ReadPageWatches(
      profile_->GetPrefs()->GetList(spaces::kPageWatchesPref));
}

bool PageWatcher::IsWatched(const GURL& url) const {
  return std::ranges::contains(watches(), url, &ai::PageWatch::url);
}

void PageWatcher::Save(const std::vector<ai::PageWatch>& watches) {
  profile_->GetPrefs()->SetList(spaces::kPageWatchesPref,
                                ai::WritePageWatches(watches));
}

void PageWatcher::Change(const std::string& id,
                         base::FunctionRef<void(ai::PageWatch&)> change) {
  std::vector<ai::PageWatch> all = watches();
  const auto it = std::ranges::find(all, id, &ai::PageWatch::id);
  if (it != all.end()) {
    change(*it);
    Save(all);
  }
}

base::FilePath PageWatcher::TextPath(const std::string& id) const {
  return profile_->GetPath().AppendASCII(kTextsDir).AppendASCII(id + ".txt");
}

void PageWatcher::Add(const GURL& url,
                      const std::u16string& title,
                      const std::u16string& interest,
                      int every_hours,
                      base::OnceCallback<void(Added)> done) {
  if (ai::RefusalFor(url, u"") != ai::LinkRefusal::kNone) {
    std::move(done).Run(Added::kRefused);
    return;
  }
  if (!IsWatched(url) && watches().size() >= ai::kMaxPageWatches) {
    std::move(done).Run(Added::kFull);
    return;
  }
  ai::PageWatch watch;
  watch.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  watch.url = url;
  watch.title = title;
  watch.interest = interest.substr(0, kMaxInterest);
  watch.every_hours = every_hours;
  first_fetcher_ = std::make_unique<PageFetcher>(
      url, base::BindOnce(&PageWatcher::OnFirstPage, base::Unretained(this),
                          std::move(watch), std::move(done)));
}

void PageWatcher::OnFirstPage(ai::PageWatch watch,
                              base::OnceCallback<void(Added)> done,
                              PageFetcher::Page page) {
  const ai::Watchable watchable = ai::WatchableFrom(
      watch.url, page.final_url, page.status, page.content);
  if (page.ok && watchable == ai::Watchable::kSignIn) {
    std::move(done).Run(Added::kSignIn);
    return;
  }
  if (!page.ok || page.status >= 400) {
    std::move(done).Run(Added::kUnreachable);
    return;
  }
  if (watchable == ai::Watchable::kNoText) {
    std::move(done).Run(Added::kNoText);
    return;
  }
  // As saved now: another may have come meanwhile.
  std::vector<ai::PageWatch> all = watches();
  for (const ai::PageWatch& other : all) {
    if (other.url == watch.url) {
      files_->PostTask(FROM_HERE, base::BindOnce(base::IgnoreResult(
                                                     &base::DeleteFile),
                                                 TextPath(other.id)));
    }
  }
  std::erase_if(all, [&](const ai::PageWatch& other) {
    return other.url == watch.url;
  });
  if (all.size() >= ai::kMaxPageWatches) {
    std::move(done).Run(Added::kFull);
    return;
  }
  files_->PostTask(
      FROM_HERE,
      base::BindOnce(base::IgnoreResult(&CompareAndStore), TextPath(watch.id),
                     std::move(page.content.text)));
  watch.last_look = base::Time::Now();
  all.push_back(std::move(watch));
  Save(all);
  std::move(done).Run(Added::kYes);
}

void PageWatcher::SetPaused(const std::string& id, bool paused) {
  Change(id, [&](ai::PageWatch& watch) {
    watch.paused = paused;
    if (!paused && watch.state != ai::PageWatch::State::kOk) {
      watch.state = ai::PageWatch::State::kOk;
      watch.last_look = base::Time();
    }
  });
}

void PageWatcher::Remove(const std::string& id) {
  std::vector<ai::PageWatch> all = watches();
  std::erase_if(all,
                [&](const ai::PageWatch& watch) { return watch.id == id; });
  Save(all);
  files_->PostTask(FROM_HERE,
                   base::BindOnce(base::IgnoreResult(&base::DeleteFile),
                                  TextPath(id)));
}

void PageWatcher::Schedule() {
  timer_.Stop();
  if (!IsEnabled() || looking_) {
    return;  // A look in progress schedules the next.
  }
  const base::Time now = base::Time::Now();
  const std::vector<ai::PageWatch> all = watches();
  if (const ai::PageWatch* next = ai::NextWatch(all, now)) {
    timer_.Start(FROM_HERE,
                 std::max({ai::NextLook(*next, now), first_look_,
                           now + kBetween}),
                 this, &PageWatcher::LookAtNext);
  }
}

void PageWatcher::LookAtNext() {
  const base::Time now = base::Time::Now();
  if (IsLowPowerMode() || focus::Session::Get().IsFocusing()) {
    timer_.Start(FROM_HERE, now + kLater, this, &PageWatcher::LookAtNext);
    return;
  }
  const std::vector<ai::PageWatch> all = watches();
  const ai::PageWatch* next = ai::NextWatch(all, now);
  if (!IsEnabled() || !next || ai::NextLook(*next, now) > now) {
    Schedule();
    return;
  }
  looking_ = true;
  fetcher_ = std::make_unique<PageFetcher>(
      next->url, base::BindOnce(&PageWatcher::OnPage, base::Unretained(this),
                                next->id));
}

void PageWatcher::OnPage(std::string id, PageFetcher::Page page) {
  const std::vector<ai::PageWatch> all = watches();
  const auto it = std::ranges::find(all, id, &ai::PageWatch::id);
  if (it == all.end()) {  // Removed meanwhile.
    looking_ = false;
    Schedule();
    return;
  }
  const ai::Watchable watchable =
      ai::WatchableFrom(it->url, page.final_url, page.status, page.content);
  if (page.ok && watchable == ai::Watchable::kSignIn) {
    looking_ = false;
    Change(id, [](ai::PageWatch& watch) {
      watch.state = ai::PageWatch::State::kSignIn;
      watch.last_look = base::Time::Now();
    });
    Notify(*it, Tr(u"Cette page demande maintenant de se connecter : Bro ne "
                   u"la suit plus."));
    return;
  }
  if (!page.ok || page.status >= 400 || watchable != ai::Watchable::kYes) {
    looking_ = false;
    Change(id, [](ai::PageWatch& watch) {
      watch.state = ai::PageWatch::State::kUnreachable;
      watch.last_look = base::Time::Now();
    });
    return;
  }
  files_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(&CompareAndStore, TextPath(id),
                     std::move(page.content.text)),
      base::BindOnce(&PageWatcher::OnCompared, weak_factory_.GetWeakPtr(),
                     id));
}

void PageWatcher::OnCompared(std::string id, ai::TextChange change) {
  const std::vector<ai::PageWatch> all = watches();
  const auto it = std::ranges::find(all, id, &ai::PageWatch::id);
  if (it == all.end() || change.empty()) {
    OnDescribed(std::move(id), std::move(change), /*answered=*/true,
                /*matches=*/false, u"");
    return;
  }
  const std::string before = change.before;
  const std::string after = change.after;
  ai::DescribeChange(
      it->title, it->interest, before, after,
      base::BindOnce(&PageWatcher::OnDescribed, weak_factory_.GetWeakPtr(),
                     std::move(id), std::move(change)));
}

void PageWatcher::OnDescribed(std::string id,
                              ai::TextChange change,
                              bool answered,
                              bool matches,
                              std::u16string text) {
  looking_ = false;
  const std::vector<ai::PageWatch> all = watches();
  const auto it = std::ranges::find(all, id, &ai::PageWatch::id);
  if (it == all.end()) {
    Schedule();
    return;
  }
  if (!answered) {
    matches = ai::MatchesInterest(change, it->interest);
  }
  if (matches && (!answered || text.empty())) {
    text = change.after.empty()
               ? Tr(u"Retiré de la page : $1", {FirstLine(change.before)})
               : Tr(u"Nouveau sur la page : $1", {FirstLine(change.after)});
  }
  text = text.substr(0, kMaxNews);
  Change(id, [&](ai::PageWatch& watch) {
    watch.state = ai::PageWatch::State::kOk;
    watch.last_look = base::Time::Now();
    if (matches) {
      watch.last_change = watch.last_look;
      watch.last_news = text;
    }
  });
  if (matches) {
    Notify(*it, text);
  }
}

void PageWatcher::Notify(const ai::PageWatch& watch,
                         const std::u16string& text) {
  NotificationDisplayServiceImpl* service =
      NotificationDisplayServiceImpl::GetForProfile(profile_);
  if (!service) {
    return;
  }
  const std::u16string site = base::UTF8ToUTF16(spaces::SiteOf(watch.url));
  service->Display(
      kNotificationType,
      message_center::Notification(
          message_center::NOTIFICATION_TYPE_SIMPLE,
          kNotificationPrefix + watch.id,
          watch.title.empty() ? site : watch.title, text, ui::ImageModel(),
          site, GURL(),
          message_center::NotifierId(
              message_center::NotifierType::SYSTEM_COMPONENT, kNotifier),
          message_center::RichNotificationData(), /*delegate=*/nullptr),
      /*metadata=*/nullptr);
}

}  // namespace bro
