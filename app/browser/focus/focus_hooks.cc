#include "bro/browser/focus/focus_hooks.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/browser/notifications/notification_blocker.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "net/base/url_util.h"
#include "ui/message_center/public/cpp/notification.h"
#include "ui/message_center/public/cpp/notifier_id.h"
#include "url/gurl.h"

namespace bro::focus {

namespace {

// "Ouvrir quand même" leads here (an address that never resolves): the
// throttle opens the site for kPass, then the page itself.
constexpr char kPassHost[] = "focus.bro.invalid";

class FocusNotificationBlocker : public NotificationBlocker {
 public:
  FocusNotificationBlocker()
      : subscription_(Session::Get().AddObserver(base::BindRepeating(
            &FocusNotificationBlocker::NotifyBlockingStateChanged,
            base::Unretained(this)))) {}

  // NotificationBlocker:
  bool ShouldBlockNotification(
      const message_center::Notification& notification) override {
    return Session::Get().IsFocusing() &&
           notification.notifier_id().type ==
               message_center::NotifierType::WEB_PAGE;
  }

 private:
  base::CallbackListSubscription subscription_;
};

std::string Escape(const std::u16string& text) {
  return base::EscapeForHTML(base::UTF16ToUTF8(text));
}

// The page a blocked site shows: the prototype's calm, the time left.
std::string BlockedPage(const GURL& url) {
  std::string site(url.host());
  if (site.starts_with("www.")) {
    site = site.substr(4);
  }
  const std::u16string host = base::UTF8ToUTF16(site);
  const Session& session = Session::Get();
  std::u16string left = Tr(u"Le focus continue.");
  if (session.IsTimed()) {
    const int minutes = std::max<int>(1, session.Remaining().InMinutes() + 1);
    left = Tr(u"Encore $1 min de focus.", {base::NumberToString16(minutes)});
  }
  const GURL pass = net::AppendQueryParameter(
      GURL(std::string("https://") + kPassHost + "/pass"), "u", url.spec());
  return "<!doctype html><html lang=\"" + std::string(IsFrench() ? "fr" : "en") +
         "\"><meta charset=\"utf-8\"><title>" + Escape(host) +
         "</title><style>"
         ":root{color-scheme:light dark;--bg:#F4F6FC;--ink:#12152B;"
         "--fg2:#4B5070;--acc:#3D5BFF;--soft:rgba(61,91,255,.12)}"
         "@media(prefers-color-scheme:dark){:root{--bg:#0A0E28;--ink:#F3F4FB;"
         "--fg2:#B9BCD3;--acc:#A9B8FF;--soft:rgba(124,108,255,.22)}}"
         "html,body{height:100%;margin:0;background:var(--bg);color:var(--ink);"
         "font:16px -apple-system,system-ui,sans-serif}"
         "main{height:100%;display:flex;flex-direction:column;"
         "align-items:center;justify-content:center;text-align:center;gap:14px}"
         ".dot{width:14px;height:14px;border-radius:50%;background:var(--acc);"
         "box-shadow:0 0 0 10px var(--soft);margin-bottom:18px}"
         "h1{font-size:30px;letter-spacing:-.02em;margin:0}"
         "p{margin:0;color:var(--fg2);line-height:1.5}"
         "a{margin-top:22px;padding:10px 20px;border-radius:999px;"
         "background:var(--soft);color:var(--acc);text-decoration:none;"
         "font-weight:600;font-size:14px}"
         "</style><main><div class=\"dot\"></div><h1>" +
         Escape(Tr(u"$1 attendra la fin du focus", {host})) + "</h1><p>" +
         Escape(left) + "<br>" +
         Escape(Tr(u"La liste des sites est dans les Réglages de Bro.")) +
         "</p><a href=\"" + base::EscapeForHTML(pass.spec()) + "\">" +
         Escape(Tr(u"Ouvrir quand même 5 min")) + "</a></main></html>";
}

class FocusThrottle : public content::NavigationThrottle {
 public:
  explicit FocusThrottle(content::NavigationThrottleRegistry& registry)
      : content::NavigationThrottle(registry) {}

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override { return Check(); }
  ThrottleCheckResult WillRedirectRequest() override { return Check(); }
  const char* GetNameForLogging() override { return "BroFocusThrottle"; }

 private:
  ThrottleCheckResult Check() {
    const GURL& url = navigation_handle()->GetURL();
    Session& session = Session::Get();
    if (url.host() == kPassHost) {
      std::string target;
      if (net::GetValueForKeyInQuery(url, "u", &target) &&
          GURL(target).SchemeIsHTTPOrHTTPS()) {
        session.AllowFor(std::string(GURL(target).host()));
        // The page itself, as a new navigation of the tab.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<content::WebContents> contents, GURL target) {
                  if (contents) {
                    contents->GetController().LoadURL(
                        target, content::Referrer(),
                        ui::PAGE_TRANSITION_LINK, std::string());
                  }
                },
                navigation_handle()->GetWebContents()->GetWeakPtr(),
                GURL(target)));
      }
      return CANCEL_AND_IGNORE;
    }
    PrefService* prefs =
        profiles::BroProfileOf(navigation_handle()->GetWebContents())
            ->GetPrefs();
    if (!prefs || !session.ShouldBlock(prefs, url)) {
      return PROCEED;
    }
    return ThrottleCheckResult(CANCEL, net::ERR_BLOCKED_BY_CLIENT,
                               BlockedPage(url));
  }
};

}  // namespace

std::unique_ptr<NotificationBlocker> CreateNotificationBlocker() {
  return std::make_unique<FocusNotificationBlocker>();
}

void MaybeAddNavigationThrottle(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInPrimaryMainFrame()) {
    registry.AddThrottle(std::make_unique<FocusThrottle>(registry));
  }
}

}  // namespace bro::focus
