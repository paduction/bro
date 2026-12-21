#ifndef BRO_BROWSER_WEBKIT_WEBKIT_SITES_H_
#define BRO_BROWSER_WEBKIT_WEBKIT_SITES_H_

#include <string>

class GURL;

namespace bro::webkit {

// Whether `url` is a player that only plays its protected videos or music in
// a browser with a licensed engine (Netflix, Disney+, Spotify…): Bro opens
// those with macOS's own (docs/WEBKIT-DRM.md). The players alone: a sign-in
// page that other sites share (accounts.spotify.com) is not one, nor the rest
// of a site that also has a player (Amazon's shop).
//
// The list only: what the user chose for a site goes first
// (webkit_choices.h). Fast, as every navigation asks.
//
// --bro-webkit-sites=HOST,… adds hosts (development).
bool IsWebKitSite(const GURL& url);

// Whether `host` (without a final dot) is in the list by itself, not as a
// subdomain of one that is.
bool IsListedHost(const std::string& host);

// The name `url`'s site is chosen and shown by: the list's host it belongs to
// ("tidal.com" for listen.tidal.com), else its own without "www.". Empty if it
// is no web page.
std::string WebKitSiteName(const GURL& url);

// A sign-in page that many sites open in a small window, and that must answer
// to the page that opened it.
bool IsSharedSignIn(const GURL& url);

}  // namespace bro::webkit

#endif  // BRO_BROWSER_WEBKIT_WEBKIT_SITES_H_
