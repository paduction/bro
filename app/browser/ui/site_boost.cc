#include "bro/browser/ui/site_boost.h"

#include <algorithm>
#include <utility>

#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "bro/browser/boosts/boost_css.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/ui/boost_zap_script.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/webkit/webkit_page.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/associated_interfaces/associated_interface_provider.h"
#include "url/gurl.h"

namespace bro {

namespace {

using boosts::Boost;

// The tabs, to show a Boost in all of its site's.
base::flat_set<raw_ptr<SiteBoost>>& Tabs() {
  static base::NoDestructor<base::flat_set<raw_ptr<SiteBoost>>> tabs;
  return *tabs;
}

// What `boost` is for one frame. A frame of another site (an embedded video)
// is only darkened with the page: its fonts and contents are its own.
boosts::mojom::DocumentBoostPtr ForFrame(const Boost& boost,
                                         bool main_frame,
                                         bool same_site) {
  auto document = boosts::mojom::DocumentBoost::New();
  document->text_percent = 100;
  if (boost.enabled) {
    document->dark = boost.dark;
    if (same_site) {
      document->css = boosts::MakeCss(boost, main_frame);
      document->text_percent = boost.text_size;
    }
  }
  return document;
}

mojo::AssociatedRemote<boosts::mojom::BoostAgent> AgentOf(
    content::RenderFrameHost* frame) {
  mojo::AssociatedRemote<boosts::mojom::BoostAgent> agent;
  frame->GetRemoteAssociatedInterfaces()->GetInterface(&agent);
  return agent;
}

std::string Json(const base::DictValue& dict) {
  return base::WriteJson(dict).value_or("{}");
}

}  // namespace

SiteBoost::SiteBoost(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<SiteBoost>(*contents) {
  Tabs().insert(this);
  // A tab already showing its page (moved from another window).
  if (BoostFor(boosts::SiteOf(contents->GetLastCommittedURL()))) {
    Refresh();
  }
}

SiteBoost::~SiteBoost() {
  Tabs().erase(this);
}

// static
std::string SiteBoost::EditableSite(content::WebContents* contents) {
  if (!contents || contents->GetBrowserContext()->IsOffTheRecord()) {
    return std::string();
  }
  const webkit::WebKitPage* webkit =
      webkit::WebKitPage::FromWebContents(contents);
  content::NavigationEntry* entry =
      contents->GetController().GetLastCommittedEntry();
  if ((webkit && webkit->shown()) || !entry ||
      entry->GetPageType() != content::PAGE_TYPE_NORMAL) {
    return std::string();
  }
  return boosts::SiteOf(contents->GetLastCommittedURL());
}

// static
Boost SiteBoost::Of(Profile* profile, std::string_view site) {
  return boosts::FindBoost(
             profile->GetOriginalProfile()->GetPrefs()->GetDict(
                 boosts::kBoostsPref),
             site)
      .value_or(Boost());
}

// static
bool SiteBoost::Save(Profile* profile,
                     std::string_view site,
                     const Boost& boost) {
  PrefService* prefs = profile->GetOriginalProfile()->GetPrefs();
  std::optional<base::DictValue> changed = boosts::WithBoost(
      prefs->GetDict(boosts::kBoostsPref), site, boost);
  if (!changed) {
    return false;
  }
  prefs->SetDict(boosts::kBoostsPref, std::move(*changed));
  for (SiteBoost* tab : Tabs()) {
    if (tab->profile()->GetOriginalProfile() ==
            profile->GetOriginalProfile() &&
        boosts::SiteOf(tab->web_contents()->GetLastCommittedURL()) == site) {
      tab->preview_.reset();
      tab->Refresh();
    }
  }
  return true;
}

void SiteBoost::Preview(const Boost& boost) {
  preview_ = boost;
  Refresh();
}

Profile* SiteBoost::profile() const {
  return profiles::BroProfileOf(web_contents());
}

std::optional<Boost> SiteBoost::BoostFor(const std::string& site) const {
  if (site.empty()) {
    return std::nullopt;
  }
  return boosts::FindBoost(
      profile()->GetOriginalProfile()->GetPrefs()->GetDict(
          boosts::kBoostsPref),
      site);
}

void SiteBoost::ReadyToCommitNavigation(content::NavigationHandle* handle) {
  // The restored page has its look already (DidFinishNavigation() checks it).
  if (handle->IsPageActivation()) {
    return;
  }
  content::RenderFrameHost* frame = handle->GetRenderFrameHost();
  const bool main_frame = handle->IsInOutermostMainFrame();
  const std::string site = boosts::SiteOf(
      main_frame ? handle->GetURL()
                 : frame->GetOutermostMainFrame()->GetLastCommittedURL());
  std::optional<Boost> boost = BoostFor(site);
  // Chromium's own page, in the site's place.
  if (boost && handle->IsErrorPage()) {
    boost = Boost();
  }
  if (!boost && !(used_ && main_frame)) {
    return;
  }
  used_ = true;
  AgentOf(frame)->SetForNextDocument(
      ForFrame(boost.value_or(Boost()), main_frame,
               main_frame || boosts::SiteOf(handle->GetURL()) == site));
}

void SiteBoost::DidFinishNavigation(content::NavigationHandle* handle) {
  if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
      handle->IsSameDocument()) {
    return;
  }
  preview_.reset();
  zap_site_.clear();
  zap_agent_.reset();
  // The browser may send the page its settings again right after this, the
  // dark mode among them; and a page gone back to may have an older Boost.
  if (used_) {
    RefreshLater();
  }
}

void SiteBoost::OnColorProviderChanged() {
  // The same, when macOS goes from light to dark.
  if (used_) {
    RefreshLater();
  }
}

void SiteBoost::RefreshLater() {
  // Twice: what the browser does then may itself be in a task to come.
  auto refresh = [](base::WeakPtr<SiteBoost> self) {
    if (self) {
      self->Refresh();
    }
  };
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::OnceClosure refresh) {
                       base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                           FROM_HERE, std::move(refresh));
                     },
                     base::BindOnce(refresh, weak_factory_.GetWeakPtr())));
}

void SiteBoost::Refresh() {
  const std::string site =
      boosts::SiteOf(web_contents()->GetLastCommittedURL());
  content::NavigationEntry* entry =
      web_contents()->GetController().GetLastCommittedEntry();
  Boost boost;
  if (entry && entry->GetPageType() == content::PAGE_TYPE_NORMAL) {
    boost = preview_ ? *preview_ : BoostFor(site).value_or(Boost());
  }
  used_ = true;
  content::RenderFrameHost* main = web_contents()->GetPrimaryMainFrame();
  main->ForEachRenderFrameHost([&](content::RenderFrameHost* frame) {
    if (!frame->IsRenderFrameLive()) {
      return;
    }
    const bool main_frame = frame == main;
    AgentOf(frame)->Update(ForFrame(
        boost, main_frame,
        main_frame ||
            (!site.empty() &&
             boosts::SiteOf(frame->GetLastCommittedURL()) == site)));
  });
}

// MARK: Hiding elements.

void SiteBoost::StartZap(base::OnceClosure done) {
  zap_site_ = EditableSite(web_contents());
  if (zap_site_.empty() ||
      !web_contents()->GetPrimaryMainFrame()->IsRenderFrameLive()) {
    zap_site_.clear();
    return;
  }
  zap_done_ = std::move(done);
  zapped_.clear();
  // Seen at once, even if the Boost was off.
  if (Boost boost = Of(profile(), zap_site_); !boost.enabled) {
    boost.enabled = true;
    Save(profile(), zap_site_, boost);
  }
  zap_agent_ = AgentOf(web_contents()->GetPrimaryMainFrame());
  // Esc and the arrows go to the page.
  web_contents()->Focus();

  auto word = [](std::u16string text) { return base::UTF16ToUTF8(text); };
  RunZap(base::StrCat(
      {kBoostZapScript, "(",
       Json(base::DictValue()
                .Set("hint", word(Tr(u"Cliquez sur ce que vous voulez "
                                     u"masquer")))
                .Set("undo", word(Tr(u"Annuler")))
                .Set("done", word(Tr(u"Terminé")))
                .Set("cannot", word(Tr(u"Bro ne peut pas masquer cet "
                                       u"élément seul")))
                .Set("image", word(Tr(u"Image")))
                .Set("video", word(Tr(u"Vidéo")))
                .Set("frame", word(Tr(u"Cadre")))
                .Set("element", word(Tr(u"Élément")))),
       ")"}));
}

void SiteBoost::RunZap(const std::string& script) {
  if (!zap_agent_) {
    return;
  }
  zap_agent_->RunZapScript(
      ISOLATED_WORLD_ID_CHROME_INTERNAL, script,
      base::BindOnce(&SiteBoost::OnZapped, weak_factory_.GetWeakPtr()));
}

void SiteBoost::OnZapped(const std::optional<std::string>& said) {
  // Another page meanwhile, or nothing: the page could not run it.
  if (zap_site_.empty() || EditableSite(web_contents()) != zap_site_ ||
      !said || said->size() > 8192) {
    zap_site_.clear();
    return;
  }
  const std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(*said, base::JSON_PARSE_RFC);
  const std::string* event = dict ? dict->FindString("event") : nullptr;
  if (!event) {
    zap_site_.clear();
    return;
  }
  if (*event == "done") {
    zap_site_.clear();
    if (zap_done_) {
      std::move(zap_done_).Run();
    }
    return;
  }

  // Read again each time: the settings may have changed it meanwhile.
  Boost boost = Of(profile(), zap_site_);
  std::u16string message;
  if (*event == "hide") {
    const std::string* selector = dict->FindString("selector");
    const std::string* label = dict->FindString("label");
    if (selector &&
        boosts::AddHidden(boost, *selector, label ? *label : std::string()) &&
        Save(profile(), zap_site_, boost)) {
      zapped_.push_back(*selector);
    } else {
      message = boost.hidden.size() >= boosts::kMaxHidden
                    ? Tr(u"Trop d’éléments masqués sur ce site")
                    : Tr(u"Bro ne peut pas masquer cet élément seul");
    }
  } else if (*event == "undo" && !zapped_.empty()) {
    std::erase_if(boost.hidden, [&](const boosts::HiddenElement& element) {
      return element.selector == zapped_.back();
    });
    zapped_.pop_back();
    Save(profile(), zap_site_, boost);
  }
  if (message.empty()) {
    message =
        zapped_.empty() ? Tr(u"Cliquez sur ce que vous voulez masquer")
        : zapped_.size() == 1
            ? Tr(u"1 élément masqué")
            : Tr(u"$1 éléments masqués",
                 {base::NumberToString16(zapped_.size())});
  }
  ContinueZap(message);
}

void SiteBoost::ContinueZap(const std::u16string& message) {
  RunZap(base::StrCat(
      {"(function(a) { if (!self.broZap) return; "
       "self.broZap.hidden(a.count, a.message); return self.broZap.next(); })(",
       Json(base::DictValue()
                .Set("count", static_cast<int>(zapped_.size()))
                .Set("message", base::UTF16ToUTF8(message))),
       ")"}));
}

WEB_CONTENTS_USER_DATA_KEY_IMPL(SiteBoost);

}  // namespace bro
