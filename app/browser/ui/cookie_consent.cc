#include "bro/browser/ui/cookie_consent.h"

#include <string>
#include <string_view>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "bro/adblock/grit/bro_adblock_resources.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/default_browser_card.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "ui/base/resource/resource_bundle.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr char16_t kMessagePrefix[] = u"bro-consent:";

// Development aid: --bro-cookie-log logs what the script reports.
bool ShouldLog() {
  static const bool log = base::CommandLine::ForCurrentProcess()->HasSwitch(
      "bro-cookie-log");
  return log;
}

PrefService* PrefsOf(content::WebContents* contents) {
  return Profile::FromBrowserContext(contents->GetBrowserContext())
      ->GetPrefs();
}

// What the script does: "accept" (on), "ask" (not asked yet), or nothing.
std::u16string_view Mode(PrefService* prefs) {
  if (prefs->GetBoolean(spaces::kCookieAutoAcceptPref)) {
    return u"accept";
  }
  if (!prefs->GetBoolean(spaces::kCookieAutoAcceptAskedPref)) {
    return u"ask";
  }
  return {};
}

// cookie_accept.js, a function expression taking the mode.
const std::u16string& Script() {
  static const base::NoDestructor<std::u16string> script([] {
    std::string_view source = base::TrimWhitespaceASCII(
        ui::ResourceBundle::GetSharedInstance().GetRawDataResource(
            IDR_BRO_COOKIE_ACCEPT),
        base::TRIM_ALL);
    if (source.ends_with(';')) {
      source.remove_suffix(1);
    }
    return base::UTF8ToUTF16(source);
  }());
  return *script;
}

// The frames where banners are: the page itself, and consent managers' own
// frames (Sourcepoint, TrustArc, Usercentrics...), not the ads' ones.
bool MayLookIn(content::RenderFrameHost* frame) {
  const GURL& url = frame->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS() || !frame->IsRenderFrameLive() ||
      !frame->GetPage().IsPrimary()) {
    return false;
  }
  if (!frame->GetParent()) {
    return true;
  }
  const std::string host = base::ToLowerASCII(url.host());
  for (std::string_view word :
       {"consent", "cmp", "privacy", "cookie", "sourcepoint", "didomi",
        "trustarc", "usercentrics", "onetrust", "cookiebot", "axept"}) {
    if (host.find(word) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

CookieConsent::CookieConsent(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<CookieConsent>(*contents) {}

CookieConsent::~CookieConsent() = default;

void CookieConsent::DOMContentLoaded(content::RenderFrameHost* frame) {
  Run(frame);
}

void CookieConsent::Run(content::RenderFrameHost* frame) {
  const std::u16string_view mode = Mode(PrefsOf(web_contents()));
  if (mode.empty() || !MayLookIn(frame)) {
    return;
  }
  std::u16string script = u"(" + Script() + u"\n)('";
  script += mode;
  script += u"');";
  frame->ExecuteJavaScriptInIsolatedWorld(script, base::NullCallback(),
                                          ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void CookieConsent::PrimaryPageChanged(content::Page& page) {
  // A wall of the page before is not one to ask about.
  ask_when_shown_ = false;
}

void CookieConsent::OnVisibilityChanged(content::Visibility visibility) {
  if (visibility == content::Visibility::VISIBLE && ask_when_shown_) {
    Ask();
  }
}

void CookieConsent::OnDidAddMessageToConsole(
    content::RenderFrameHost* source_frame,
    blink::mojom::ConsoleMessageLevel log_level,
    const std::u16string& message,
    int32_t line_no,
    const std::u16string& source_id,
    const std::optional<std::u16string>& untrusted_stack_trace) {
  // cookie_accept.js's console.debug(). The page could write the same: at
  // most, it shows the card once.
  if (log_level != blink::mojom::ConsoleMessageLevel::kVerbose ||
      !message.starts_with(kMessagePrefix) || !source_frame ||
      !source_frame->GetPage().IsPrimary()) {
    return;
  }
  std::optional<base::Value> value = base::JSONReader::Read(
      base::UTF16ToUTF8(
          std::u16string_view(message).substr(std::size(kMessagePrefix) - 1)),
      base::JSON_PARSE_RFC);
  const base::DictValue* dict = value ? value->GetIfDict() : nullptr;
  const std::string* event = dict ? dict->FindString("event") : nullptr;
  if (!event) {
    return;
  }
  if (ShouldLog()) {
    LOG(INFO) << "Bro cookies: " << *event << " "
              << source_frame->GetLastCommittedURL().host();
  }
  if (*event == "wall") {
    Ask();
  }
}

void CookieConsent::Ask() {
  ask_when_shown_ = false;
  content::WebContents* contents = web_contents();
  if (Mode(PrefsOf(contents)) != u"ask") {
    return;
  }
  if (contents->GetVisibility() != content::Visibility::VISIBLE) {
    ask_when_shown_ = true;
    return;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  // One card at a time: another wall will ask.
  if (!tab || !tab->GetBrowserWindowInterface() ||
      DefaultBrowserCard::IsShowing()) {
    return;
  }
  // The answer is kept even if the tab closes meanwhile.
  Profile* profile = Profile::FromBrowserContext(contents->GetBrowserContext());
  DefaultBrowserCard::Show(
      tab->GetBrowserWindowInterface(),
      base::BindOnce(&CookieConsent::OnAnswer, profile->GetWeakPtr(),
                     contents->GetWeakPtr(), false),
      DefaultBrowserCard::Kind::kCookies,
      base::BindOnce(&CookieConsent::OnAnswer, profile->GetWeakPtr(),
                     contents->GetWeakPtr(), true));
}

// static
void CookieConsent::OnAnswer(base::WeakPtr<Profile> profile,
                             base::WeakPtr<content::WebContents> contents,
                             bool accept) {
  if (!profile) {
    return;
  }
  PrefService* prefs = profile->GetPrefs();
  prefs->SetBoolean(spaces::kCookieAutoAcceptAskedPref, true);
  prefs->SetBoolean(spaces::kCookieAutoAcceptPref, accept);
  if (ShouldLog()) {
    LOG(INFO) << "Bro cookies: réponse " << (accept ? "oui" : "non");
  }
  CookieConsent* consent =
      contents ? CookieConsent::FromWebContents(contents.get()) : nullptr;
  if (!accept || !consent) {
    return;
  }
  // The wall that asked: accepted now (the scripts there switch mode).
  contents->GetPrimaryMainFrame()->ForEachRenderFrameHost(
      [consent](content::RenderFrameHost* frame) { consent->Run(frame); });
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(CookieConsent);

}  // namespace bro
