#include "bro/browser/webkit/webkit_sites.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "base/command_line.h"
#include "base/containers/fixed_flat_set.h"
#include "base/no_destructor.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "url/gurl.h"

namespace bro::webkit {

namespace {

// With their subdomains. What is seen and what is only believed about each:
// docs/WEBKIT-DRM.md, 2. A service that plays without protection (Arte, BBC
// iPlayer, Qobuz…), or may, is left out: if a page of it needs the other
// engine, Bro offers it (ui/webkit_offer.h).
constexpr auto kSites = base::MakeFixedFlatSet<std::string_view>({
    // Everywhere.
    "crunchyroll.com",
    "dazn.com",
    "disneyplus.com",
    "hbomax.com",
    "max.com",
    "mubi.com",
    "netflix.com",
    "paramountplus.com",
    "primevideo.com",
    "rakuten.tv",
    "tv.apple.com",
    // Music.
    "music.amazon.ca",
    "music.amazon.co.jp",
    "music.amazon.co.uk",
    "music.amazon.com",
    "music.amazon.com.au",
    "music.amazon.com.br",
    "music.amazon.com.mx",
    "music.amazon.de",
    "music.amazon.es",
    "music.amazon.fr",
    "music.amazon.in",
    "music.amazon.it",
    "music.apple.com",
    "open.spotify.com",
    "tidal.com",
    "www.deezer.com",
    // France.
    "canalplus.com",
    "lacinetek.com",
    "m6.fr",
    "molotov.tv",
    "mycanal.fr",
    "sooner.fr",
    "tf1.fr",
    "tv.orange.fr",
    // United Kingdom.
    "channel4.com",
    "channel5.com",
    "nowtv.com",
    // Germany, Austria, Switzerland.
    "joyn.at",
    "joyn.ch",
    "joyn.de",
    "plus.rtl.de",
    "waipu.tv",
    "web.magentatv.de",
    "wowtv.de",
    "zattoo.com",
    // Spain, Portugal.
    "atresplayer.com",
    "filmin.es",
    "filmin.pt",
    "mediasetinfinity.es",
    "ver.movistarplus.es",
    // Italy.
    "mediasetinfinity.mediaset.it",
    "nowtv.it",
    "timvision.it",
    // Elsewhere in Europe.
    "npo.nl",
    "skyshowtime.com",
    "streamz.be",
    "tv4play.se",
    "viaplay.com",
    "videoland.com",
    "vtmgo.be",
    // United States, Canada.
    "amcplus.com",
    "athome.fandango.com",
    "britbox.com",
    "crave.ca",
    "discoveryplus.com",
    "fandangoathome.com",
    "fubo.tv",
    "hulu.com",
    "mgmplus.com",
    "peacocktv.com",
    "philo.com",
    "shudder.com",
    "sling.com",
    "starz.com",
    "tv.youtube.com",
    // Latin America.
    "clarovideo.com",
    "directvgo.com",
    "globoplay.globo.com",
    "vix.com",
});

// Of those, hosts where other sites sign in.
constexpr auto kNotPlayers = base::MakeFixedFlatSet<std::string_view>({
    "login.tidal.com",
});

// Amazon's shops, where Prime Video is a part ("www." aside).
constexpr auto kAmazon = base::MakeFixedFlatSet<std::string_view>({
    "amazon.ae",     "amazon.ca",     "amazon.co.jp",  "amazon.co.uk",
    "amazon.co.za",  "amazon.com",    "amazon.com.au", "amazon.com.be",
    "amazon.com.br", "amazon.com.mx", "amazon.com.tr", "amazon.de",
    "amazon.eg",     "amazon.es",     "amazon.fr",     "amazon.ie",
    "amazon.in",     "amazon.it",     "amazon.nl",     "amazon.pl",
    "amazon.sa",     "amazon.se",     "amazon.sg",
});

constexpr std::string_view kItv = "itv.com";

const std::vector<std::string>& Added() {
  static const base::NoDestructor<std::vector<std::string>> added(
      base::SplitString(
          base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
              "bro-webkit-sites"),
          ",", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY));
  return *added;
}

// "www.netflix.com." is netflix.com's too.
std::string_view HostOf(const GURL& url) {
  std::string_view host = url.host();
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  return host;
}

std::string_view WithoutWww(std::string_view host) {
  if (host.starts_with("www.")) {
    host.remove_prefix(4);
  }
  return host;
}

// Whether `path` is `folder` or in it, whatever the case of its letters.
bool IsIn(std::string_view path, std::string_view folder) {
  return base::StartsWith(path, folder,
                          base::CompareCase::INSENSITIVE_ASCII) &&
         (path.size() == folder.size() || path[folder.size()] == '/');
}

// The sites only a part of which is a player. Empty: not one of those.
std::string_view SiteByPath(const GURL& url, std::string_view host) {
  const std::string_view site = WithoutWww(host);
  std::string_view path = url.path();
  if (kAmazon.contains(site)) {
    // The shop in another language: "/-/en/gp/video".
    if (path.starts_with("/-/")) {
      const size_t slash = path.find('/', 3);
      path = slash == std::string_view::npos ? std::string_view()
                                             : path.substr(slash);
    }
    return IsIn(path, "/gp/video") || IsIn(path, "/Prime-Video")
               ? site
               : std::string_view();
  }
  // ITVX, beside the channel's news.
  if (site == kItv && IsIn(path, "/watch")) {
    return site;
  }
  return {};
}

bool IsListed(std::string_view host) {
  return kSites.contains(host) || std::ranges::contains(Added(), host);
}

// The list's host `url` belongs to, or empty. One lookup for each part of
// its host.
std::string_view ListedSite(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS() || url.HostIsIPAddress()) {
    return {};
  }
  const std::string_view host = HostOf(url);
  for (std::string_view rest = host; !rest.empty();) {
    if (kNotPlayers.contains(rest)) {
      return {};
    }
    if (IsListed(rest)) {
      return rest;
    }
    const size_t dot = rest.find('.');
    if (dot == std::string_view::npos) {
      break;
    }
    rest.remove_prefix(dot + 1);
  }
  return SiteByPath(url, host);
}

}  // namespace

bool IsWebKitSite(const GURL& url) {
  return !ListedSite(url).empty();
}

bool IsListedHost(const std::string& host) {
  return IsListed(host);
}

std::string WebKitSiteName(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return std::string();
  }
  // The whole name of the entries that start with "www.": the site is the
  // same without.
  const std::string_view listed = ListedSite(url);
  return std::string(WithoutWww(listed.empty() ? HostOf(url) : listed));
}

bool IsSharedSignIn(const GURL& url) {
  if (!url.SchemeIs("https")) {
    return false;
  }
  static constexpr auto kHosts = base::MakeFixedFlatSet<std::string_view>({
      "accounts.google.com",
      "appleid.apple.com",
      "www.facebook.com",
  });
  const std::string_view host = HostOf(url);
  if (host == "www.facebook.com") {
    // Its sign-in window, not a link to a page there.
    return url.path().find("/dialog/") != std::string_view::npos ||
           url.path().starts_with("/login");
  }
  return kHosts.contains(host);
}

}  // namespace bro::webkit
