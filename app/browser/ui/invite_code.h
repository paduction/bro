#ifndef BRO_BROWSER_UI_INVITE_CODE_H_
#define BRO_BROWSER_UI_INVITE_CODE_H_

#include <string>
#include <string_view>

class GURL;

namespace bro::invites {

// An invitation's code: ten letters and digits, none to be taken for another
// (no i, l, o, 0 nor 1). The site checks the same (site/static/invite.php).
std::string NewCode();
bool IsCode(std::string_view code);

// The link to share for `code`, on `site` (https://browith.me/), and back:
// empty when `url` is not one.
GURL LinkFor(const GURL& site, std::string_view code);
std::string CodeInLink(const GURL& site, const GURL& url);

// The code in the name of a downloaded Bro ("Bro-2026.12.20-arm64-1a2b3c4d-i-
// CODE.dmg", site/static/download.php; a browser may have added " (1)" or
// "-2"), or empty.
std::string CodeInFileName(std::string_view name);

}  // namespace bro::invites

#endif  // BRO_BROWSER_UI_INVITE_CODE_H_
