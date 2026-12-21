#include "bro/browser/privacy/link_cleaner.h"

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"

namespace bro::privacy {

namespace {

// Click identifiers (lower case): Meta, Google Ads, Microsoft Ads, Yandex,
// TikTok, X, LinkedIn, Mailchimp, HubSpot, Marketo, Instagram, Branch,
// Adobe, Openstat, Vero, Olytics, Pinterest, Wicked Reports.
constexpr auto kNames = base::MakeFixedFlatSet<std::string_view>({
    "fbclid",  "gclid",          "gclsrc",          "dclid",
    "gbraid",  "wbraid",         "msclkid",         "yclid",
    "ttclid",  "twclid",         "li_fat_id",       "mc_eid",
    "mc_cid",  "_hsenc",         "_hsmi",           "__hssc",
    "__hstc",  "__hsfp",         "hsctatracking",   "mkt_tok",
    "igshid",  "igsh",           "_branch_match_id", "s_kwcid",
    "ef_id",   "_openstat",      "vero_id",         "vero_conv",
    "oly_anon_id", "oly_enc_id", "epik",            "wickedid",
    "mibextid", "_gl",           "srsltid",
});

// Campaign tags: Google Analytics, Matomo (pk_, mtm_), HubSpot ads.
constexpr std::string_view kPrefixes[] = {"utm_", "pk_", "mtm_", "hsa_"};

// "si", the share identifier, only where it is one.
bool IsShareSite(const GURL& url) {
  const std::string_view host = url.host();
  return host == "youtu.be" || host == "youtube.com" ||
         host.ends_with(".youtube.com") || host == "open.spotify.com";
}

bool IsTracking(std::string_view key, const GURL& url) {
  const std::string name = base::ToLowerASCII(key);
  if (kNames.contains(name)) {
    return true;
  }
  for (std::string_view prefix : kPrefixes) {
    if (name.starts_with(prefix)) {
      return true;
    }
  }
  return name == "si" && IsShareSite(url);
}

}  // namespace

GURL CleanUrl(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS() || !url.has_query()) {
    return url;
  }
  const std::string_view query = url.query();
  std::vector<std::string_view> kept;
  bool removed = false;
  for (std::string_view part : base::SplitStringPiece(
           query, "&", base::KEEP_WHITESPACE, base::SPLIT_WANT_ALL)) {
    const std::string_view key = part.substr(0, part.find('='));
    if (!key.empty() && IsTracking(key, url)) {
      removed = true;
    } else {
      kept.push_back(part);
    }
  }
  if (!removed) {
    return url;
  }
  GURL::Replacements replacements;
  const std::string clean = base::JoinString(kept, "&");
  if (clean.empty()) {
    replacements.ClearQuery();
  } else {
    replacements.SetQueryStr(clean);
  }
  return url.ReplaceComponents(replacements);
}

// static
std::unique_ptr<blink::URLLoaderThrottle> LinkCleanerThrottle::MaybeCreate(
    const network::ResourceRequest& request) {
  if (request.destination != network::mojom::RequestDestination::kDocument) {
    return nullptr;
  }
  return std::make_unique<LinkCleanerThrottle>();
}

LinkCleanerThrottle::LinkCleanerThrottle() = default;
LinkCleanerThrottle::~LinkCleanerThrottle() = default;

void LinkCleanerThrottle::DetachFromCurrentSequence() {}

void LinkCleanerThrottle::WillStartRequest(network::ResourceRequest* request,
                                           bool* defer) {
  // Only what can be asked again without its body.
  if (request->method == "GET") {
    request->url = CleanUrl(request->url);
  }
}

void LinkCleanerThrottle::WillRedirectRequest(
    net::RedirectInfo* redirect_info,
    const network::mojom::URLResponseHead& response_head,
    bool* defer,
    network::HttpRequestHeadersUpdateParams* headers_update_params) {
  if (redirect_info->new_method == "GET") {
    redirect_info->new_url = CleanUrl(redirect_info->new_url);
  }
}

}  // namespace bro::privacy
