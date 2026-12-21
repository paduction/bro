#include "bro/renderer/adblock/cosmetic_agent.h"

#include <utility>

#include "base/json/json_writer.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "bro/adblock/cosmetic_rules.h"
#include "bro/adblock/grit/bro_adblock_resources.h"
#include "bro/renderer/adblock/cosmetic_rules_store.h"
#include "bro/renderer/webkit/protected_media_agent.h"
#include "bro/renderer/boosts/boost_agent.h"
#include "components/subresource_filter/content/renderer/subresource_filter_agent.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/renderer/render_frame.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_element.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "third_party/blink/public/web/web_script_source.h"
#include "ui/base/resource/resource_bundle.h"
#include "url/gurl.h"
#include "v8/include/v8-context.h"
#include "v8/include/v8-isolate.h"
#include "v8/include/v8-local-handle.h"
#include "v8/include/v8-microtask-queue.h"
#include "v8/include/v8-primitive.h"
#include "v8/include/v8-script.h"
#include "v8/include/v8-exception.h"

namespace bro::adblock {

namespace {

// Rescans after load: ad slots that scripts add late.
constexpr base::TimeDelta kFirstRescan = base::Seconds(2);
constexpr base::TimeDelta kNextRescan = base::Seconds(4);
constexpr int kRescans = 2;

std::vector<std::string_view> Lines(std::string_view list) {
  return base::SplitStringPiece(list, "\n", base::KEEP_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY);
}

// "www.example.com" -> www.example.com, www.*, example.com, example.*, com:
// the domains whose rules apply, "example.*" being any "example" site.
std::vector<std::string> DomainCandidates(std::string_view host) {
  std::vector<std::string> domains;
  while (!host.empty()) {
    domains.emplace_back(host);
    const size_t dot = host.find('.');
    if (dot == std::string_view::npos) {
      break;
    }
    domains.push_back(base::StrCat({host.substr(0, dot), ".*"}));
    host = host.substr(dot + 1);
  }
  return domains;
}

// Whether Chromium's subresource filter filters this frame's document: Bro's
// activation, the ruleset, and the site's "Ads" setting all agree.
bool IsFiltering(content::RenderFrame* render_frame) {
  auto* agent = subresource_filter::SubresourceFilterAgent::Get(render_frame);
  return agent && agent->IsFilteringCurrentDocument();
}

}  // namespace

CosmeticAgent::CosmeticAgent(content::RenderFrame* render_frame)
    : content::RenderFrameObserver(render_frame) {
  // Chromium makes one of Bro's agents in each frame, this one: the others
  // come with it. Owned by `render_frame`.
  new webkit::ProtectedMediaAgent(render_frame);
  new boosts::BoostAgent(render_frame);
}

CosmeticAgent::~CosmeticAgent() = default;

CosmeticAgent::DocumentRules::DocumentRules() = default;
CosmeticAgent::DocumentRules::DocumentRules(DocumentRules&&) = default;
CosmeticAgent::DocumentRules::~DocumentRules() = default;

std::optional<CosmeticAgent::DocumentRules> CosmeticAgent::RulesForDocument()
    const {
  if (!IsFiltering(render_frame())) {
    return std::nullopt;
  }
  DocumentRules document;
  document.rules = CosmeticRulesStore::Current();
  const CosmeticRules* const lists = document.rules->lists();
  const CosmeticRules* const user = document.rules->user();
  // about:blank and srcdoc frames belong to the site that made them (pages
  // take untouched natives from such frames): use their origin.
  const blink::WebDocument web_document =
      render_frame()->GetWebFrame()->GetDocument();
  const GURL url = web_document.Url();
  std::string host;
  if (url.SchemeIsHTTPOrHTTPS()) {
    host = url.host();
  } else {
    const blink::WebSecurityOrigin origin = web_document.GetSecurityOrigin();
    const std::string scheme = origin.Protocol().Utf8();
    if (origin.IsOpaque() || (scheme != "http" && scheme != "https")) {
      return std::nullopt;
    }
    host = origin.Host().Utf8();
  }
  auto add = [&document](const CosmeticRules* rules, std::string_view domain) {
    const std::optional<CosmeticRules::Domain> found =
        rules ? rules->ForDomain(domain) : std::nullopt;
    if (!found) {
      return;
    }
    document.flags |= found->flags;
    std::ranges::copy(Lines(found->hide), std::back_inserter(document.hide));
    std::ranges::copy(Lines(found->unhide),
                      std::back_inserter(document.unhide));
    std::ranges::copy(Lines(found->scriptlets),
                      std::back_inserter(document.scriptlets));
  };
  for (const std::string& domain : DomainCandidates(host)) {
    add(lists, domain);
    add(user, domain);
  }
  // Every site: where the user's exceptions without a domain are.
  add(user, "*");
  if (document.flags & CosmeticRules::kNoCosmetic) {
    return std::nullopt;
  }
  // Cookie banners refused on every site (scriptlets.js: bro-cookies).
  document.scriptlets.push_back("bro-cookies");
  if (!(document.flags & CosmeticRules::kNoGeneric)) {
    for (const CosmeticRules* rules : {lists, user}) {
      if (rules) {
        std::ranges::copy(Lines(rules->AlwaysSelectors()),
                          std::back_inserter(document.hide));
      }
    }
  }
  return document;
}

void CosmeticAgent::DidCreateScriptContext(v8::Local<v8::Context> context,
                                           int32_t world_id) {
  // The page's own world, before any of its scripts.
  if (world_id != content::ISOLATED_WORLD_ID_GLOBAL) {
    return;
  }
  if (std::optional<DocumentRules> document = RulesForDocument()) {
    RunScriptlets(context, document->scriptlets);
  }
}

void CosmeticAgent::DidCreateDocumentElement() {
  // A new document: start over.
  active_ = false;
  generic_ = false;
  unhide_.clear();
  rules_.reset();
  seen_keys_.clear();
  scans_left_ = 0;
  rescan_timer_.Stop();

  std::optional<DocumentRules> document = RulesForDocument();
  if (!document) {
    return;
  }
  active_ = true;
  rules_ = document->rules;
  generic_ = !(document->flags & CosmeticRules::kNoGeneric);
  unhide_.insert(document->unhide.begin(), document->unhide.end());
  Hide(document->hide);
}

void CosmeticAgent::DidDispatchDOMContentLoadedEvent() {
  ScanPage();
}

void CosmeticAgent::DidFinishLoad() {
  ScanPage();
  if (!active_ || !generic_) {
    return;
  }
  scans_left_ = kRescans;
  rescan_timer_.Start(FROM_HERE, kFirstRescan, this, &CosmeticAgent::Rescan);
}

void CosmeticAgent::Rescan() {
  ScanPage();
  if (--scans_left_ > 0) {
    rescan_timer_.Start(FROM_HERE, kNextRescan, this, &CosmeticAgent::Rescan);
  }
}

void CosmeticAgent::OnDestruct() {
  delete this;
}

void CosmeticAgent::ScanPage() {
  if (!active_ || !generic_) {
    return;
  }
  blink::WebDocument document = render_frame()->GetWebFrame()->GetDocument();
  if (document.IsNull()) {
    return;
  }
  std::vector<std::string_view> hide;
  auto add_key = [&](std::string key) {
    if (!seen_keys_.insert(key).second) {
      return;
    }
    for (const CosmeticRules* rules : {rules_->lists(), rules_->user()}) {
      if (rules) {
        std::ranges::copy(Lines(rules->GenericSelectors(key)),
                          std::back_inserter(hide));
      }
    }
  };
  for (const blink::WebElement& element :
       document.QuerySelectorAll(blink::WebString::FromUtf8("[id],[class]"))) {
    const std::string id = element.GetIdAttribute().Utf8();
    if (!id.empty()) {
      add_key(base::StrCat({"#", id}));
    }
    const std::string classes =
        element.GetAttribute(blink::WebString::FromUtf8("class")).Utf8();
    for (std::string_view name :
         base::SplitStringPiece(classes, base::kWhitespaceASCII,
                                base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)) {
      add_key(base::StrCat({".", name}));
    }
  }
  Hide(hide);
}

void CosmeticAgent::RunScriptlets(
    v8::Local<v8::Context> context,
    const std::vector<std::string_view>& scriptlets) {
  if (scriptlets.empty()) {
    return;
  }
  // scriptlets.js is a function expression taking the calls.
  std::string_view library = base::TrimWhitespaceASCII(
      ui::ResourceBundle::GetSharedInstance().GetRawDataResource(
          IDR_BRO_ADBLOCK_SCRIPTLETS),
      base::TRIM_ALL);
  if (library.ends_with(';')) {
    library.remove_suffix(1);
  }
  base::ListValue calls;
  for (std::string_view scriptlet : scriptlets) {
    base::ListValue call;
    for (std::string_view part : base::SplitStringPiece(
             scriptlet, "\t", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
      call.Append(part);
    }
    calls.Append(std::move(call));
  }
  std::optional<std::string> json = base::WriteJson(calls);
  if (!json) {
    return;
  }
  const std::string script =
      base::StrCat({"(", library, "\n)(", *json, ");"});

  // Run directly in the new context: the page's scripts have not started.
  v8::Isolate* isolate = v8::Isolate::GetCurrent();
  v8::HandleScope handle_scope(isolate);
  v8::Context::Scope context_scope(context);
  v8::MicrotasksScope microtasks(context,
                                 v8::MicrotasksScope::kDoNotRunMicrotasks);
  v8::TryCatch try_catch(isolate);  // Never into the page.
  v8::Local<v8::String> source;
  v8::Local<v8::Script> compiled;
  if (v8::String::NewFromUtf8(isolate, script.data(),
                              v8::NewStringType::kNormal,
                              static_cast<int>(script.size()))
          .ToLocal(&source) &&
      v8::Script::Compile(context, source).ToLocal(&compiled)) {
    std::ignore = compiled->Run(context);
  }
}

void CosmeticAgent::Hide(const std::vector<std::string_view>& selectors) {
  // One rule per selector: an invalid one only drops itself.
  std::string css;
  for (std::string_view selector : selectors) {
    if (unhide_.contains(selector) ||
        selector.find_first_of("{}") != std::string_view::npos) {
      continue;
    }
    base::StrAppend(&css, {selector, "{display:none!important}\n"});
  }
  if (css.empty()) {
    return;
  }
  render_frame()->GetWebFrame()->GetDocument().InsertStyleSheet(
      blink::WebString::FromUtf8(css), nullptr, blink::WebCssOrigin::kUser);
}

}  // namespace bro::adblock
