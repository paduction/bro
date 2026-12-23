#include "bro/browser/ui/invites.h"

#include <map>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/memory/ptr_util.h"
#include "base/no_destructor.h"
#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/invite_code.h"
#include "bro/browser/ui/invites_mac.h"
#include "bro/browser/ui/site_menu.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "net/base/load_flags.h"
#include "net/http/http_request_headers.h"
#include "net/http/http_response_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr char kSite[] = "https://browith.me/";
// After the launch, once it is quiet; then each day.
constexpr base::TimeDelta kFirst = base::Seconds(45);
constexpr base::TimeDelta kEvery = base::Hours(24);
// Between two questions, when the settings are opened again and again.
constexpr base::TimeDelta kBetween = base::Seconds(20);
// How long after its installation a Bro may still be told who invited it.
constexpr base::TimeDelta kNew = base::Days(14);
constexpr size_t kMaxAnswer = 4096;

constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("bro_invites", R"(
      semantics {
        sender: "Bro invitations"
        description:
          "Someone who shares Bro unlocks icons when it gets installed: the "
          "new Bro says once which link it came from, and the one that "
          "shared asks how many installations its link brought."
        trigger:
          "First launch of a Bro downloaded from an invitation; once a day "
          "after the user shared an invitation, until the icons are unlocked."
        data:
          "The invitation's random code, and a random number drawn for this "
          "request. No cookies."
        destination: OTHER
      }
      policy {
        cookies_allowed: NO
        setting: "None: nothing is sent unless an invitation is used."
        policy_exception_justification: "Not implemented yet."
      })");

std::map<Profile*, std::unique_ptr<Invites>>& All() {
  static base::NoDestructor<std::map<Profile*, std::unique_ptr<Invites>>> all;
  return *all;
}

// Development aid: --bro-invite-site=http://127.0.0.1:8792/
const GURL& Site() {
  static const base::NoDestructor<GURL> site([] {
    const base::CommandLine* command_line =
        base::CommandLine::ForCurrentProcess();
    return command_line->HasSwitch("bro-invite-site")
               ? GURL(command_line->GetSwitchValueASCII("bro-invite-site"))
               : GURL(kSite);
  }());
  return *site;
}

std::unique_ptr<network::SimpleURLLoader> Load(
    const GURL& url,
    const std::string& form,
    network::SimpleURLLoader::BodyAsStringCallback done) {
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->load_flags = net::LOAD_BYPASS_CACHE | net::LOAD_DISABLE_CACHE;
  if (!form.empty()) {
    request->method = net::HttpRequestHeaders::kPostMethod;
  }
  auto loader =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  if (!form.empty()) {
    loader->AttachStringForUpload(form, "application/x-www-form-urlencoded");
  }
  loader->SetTimeoutDuration(base::Seconds(20));
  loader->DownloadToString(g_browser_process->shared_url_loader_factory().get(),
                           std::move(done), kMaxAnswer);
  return loader;
}

int StatusOf(const network::SimpleURLLoader& loader) {
  return loader.ResponseInfo() && loader.ResponseInfo()->headers
             ? loader.ResponseInfo()->headers->response_code()
             : 0;
}

}  // namespace

// The pages of one tab, in a Bro that may have been invited.
class Invites::TabWatcher
    : public content::WebContentsObserver,
      public content::WebContentsUserData<Invites::TabWatcher> {
 public:
  ~TabWatcher() override = default;

  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
        handle->IsErrorPage()) {
      return;
    }
    if (Invites* invites = ForProfile(
            profiles::BroProfileOf(web_contents()))) {
      invites->OnLinkOpened(handle->GetURL());
    }
  }

 private:
  friend class content::WebContentsUserData<TabWatcher>;
  explicit TabWatcher(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<TabWatcher>(*contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(Invites::TabWatcher);

// static
void Invites::EnsureForProfile(Profile* profile) {
  if (profile && !profile->IsOffTheRecord() && !All().contains(profile)) {
    All()[profile] = base::WrapUnique(new Invites(profile));
  }
}

// static
Invites* Invites::ForProfile(Profile* profile) {
  const auto it = All().find(profile);
  return it == All().end() ? nullptr : it->second.get();
}

Invites::Invites(Profile* profile) : profile_(profile) {
  observation_.Observe(profile);
  if (!prefs()->GetBoolean(spaces::kOnboardingDonePref) &&
      prefs()->GetTime(spaces::kInviteInstalledPref).is_null()) {
    prefs()->SetTime(spaces::kInviteInstalledPref, base::Time::Now());
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::MayBlock(), base::WithBaseSyncPrimitives(),
         base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&CodeOfOpenDiskImage),
        base::BindOnce(&Invites::Accept, weak_factory_.GetWeakPtr()));
  }
  first_.Start(FROM_HERE, kFirst,
               base::BindOnce(&Invites::Update, base::Unretained(this)));
  daily_.Start(FROM_HERE, kEvery,
               base::BindRepeating(&Invites::Update, base::Unretained(this)));
}

Invites::~Invites() = default;

void Invites::OnProfileWillBeDestroyed(Profile* profile) {
  All().erase(profile);  // Deletes this.
}

PrefService* Invites::prefs() const {
  return profile_->GetPrefs();
}

// static
bool Invites::IconsUnlocked(const PrefService* prefs) {
  return prefs->GetInteger(spaces::kInviteCountPref) >= kForIcons;
}

void Invites::Share(views::View* anchor) {
  std::string code = prefs()->GetString(spaces::kInviteCodePref);
  if (!invites::IsCode(code)) {
    code = invites::NewCode();
    prefs()->SetString(spaces::kInviteCodePref, code);
  }
  ShareLink(anchor, invites::LinkFor(Site(), code),
            Tr(u"J’utilise Bro, un navigateur gratuit pour Mac qui range les "
               u"onglets dans une barre latérale. Essaie-le :"),
            Tr(u"Essaie Bro, mon navigateur"));
}

void Invites::Refresh() {
  if (asked_.is_null() || base::TimeTicks::Now() - asked_ >= kBetween) {
    Update();
  }
}

bool Invites::MayBeInvited() const {
  const base::Time installed = prefs()->GetTime(spaces::kInviteInstalledPref);
  return !installed.is_null() && base::Time::Now() - installed < kNew &&
         prefs()->GetString(spaces::kInviteFromPref).empty();
}

void Invites::OnLinkOpened(const GURL& url) {
  Accept(invites::CodeInLink(Site(), url));
}

void Invites::WatchTab(content::WebContents* contents) {
  if (MayBeInvited()) {
    TabWatcher::CreateForWebContents(contents);
  }
}

void Invites::Accept(const std::string& code) {
  if (!invites::IsCode(code) || !MayBeInvited() ||
      code == prefs()->GetString(spaces::kInviteCodePref)) {
    return;
  }
  prefs()->SetString(spaces::kInviteFromPref, code);
  prefs()->SetString(spaces::kInviteToTellPref,
                     base::HexEncodeLower(base::RandBytesAsVector(16)));
  Tell();
}

void Invites::Update() {
  Tell();
  Ask();
}

void Invites::Tell() {
  const std::string token = prefs()->GetString(spaces::kInviteToTellPref);
  if (token.empty() || telling_) {
    return;
  }
  telling_ =
      Load(Site().Resolve("/invite.php"),
           base::StrCat({"code=", prefs()->GetString(spaces::kInviteFromPref),
                         "&install=", token}),
           base::BindOnce(&Invites::OnTold, weak_factory_.GetWeakPtr()));
}

void Invites::OnTold(std::optional<std::string> body) {
  const int status = StatusOf(*telling_);
  telling_.reset();
  // Offline, or the site is down: told later.
  if (!body && status != 400) {
    return;
  }
  prefs()->ClearPref(spaces::kInviteToTellPref);
  if (body) {
    prefs()->SetInteger(spaces::kInviteNewsPref,
                        static_cast<int>(News::kRecognized));
  }
}

void Invites::Ask() {
  const std::string code = prefs()->GetString(spaces::kInviteCodePref);
  if (code.empty() || asking_ || IconsUnlocked(prefs())) {
    return;
  }
  asked_ = base::TimeTicks::Now();
  asking_ = Load(Site().Resolve(base::StrCat({"/invite.php?code=", code})),
                 std::string(),
                 base::BindOnce(&Invites::OnCount, weak_factory_.GetWeakPtr()));
}

void Invites::OnCount(std::optional<std::string> body) {
  asking_.reset();
  if (!body) {
    return;
  }
  const std::optional<base::DictValue> answer =
      base::JSONReader::ReadDict(*body, base::JSON_PARSE_RFC);
  const std::optional<int> count =
      answer ? answer->FindInt("installs") : std::nullopt;
  // Never less: what was unlocked stays.
  if (!count || *count <= prefs()->GetInteger(spaces::kInviteCountPref)) {
    return;
  }
  const bool before = IconsUnlocked(prefs());
  prefs()->SetInteger(spaces::kInviteCountPref, *count);
  if (!before && IconsUnlocked(prefs())) {
    prefs()->SetInteger(spaces::kInviteNewsPref,
                        static_cast<int>(News::kUnlocked));
  }
}

Invites::News Invites::news() const {
  switch (prefs()->GetInteger(spaces::kInviteNewsPref)) {
    case static_cast<int>(News::kUnlocked):
      return News::kUnlocked;
    case static_cast<int>(News::kRecognized):
      return News::kRecognized;
  }
  return News::kNone;
}

void Invites::NewsShown() {
  prefs()->ClearPref(spaces::kInviteNewsPref);
}

}  // namespace bro
