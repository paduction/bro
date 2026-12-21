#ifndef BRO_BROWSER_AI_LINK_SAFETY_H_
#define BRO_BROWSER_AI_LINK_SAFETY_H_

#include <string_view>

class GURL;

// Which addresses Bro may read by itself, before the user opens them (a
// link's preview) or while they are away (a page watched). Pure, for the
// unit tests.
namespace bro::ai {

enum class LinkRefusal {
  kNone,
  // Not a page of the public web: another scheme, a local or private
  // address, an IP address, an unusual port, a name and a password.
  kNotPublic,
  // Opening it may do something: sign out, unsubscribe, delete, pay, vote…
  kActs,
  // It carries a code or a token (a one-time or a personal link).
  kSecret,
};

// Whether the address alone is of the public web. (What its name leads to is
// checked when connecting: kURLLoadOptionBlockLocalRequest, page_fetcher.cc.)
bool IsPublicWebAddress(const GURL& url);

// Bro's reading sends no cookies, so a link cannot act as the user; one that
// carries all it needs in its address (an "unsubscribe" link of an email)
// still could. Read from the address, and from the link's own words
// (`link_text`, may be empty). Refuses too much rather than too little.
LinkRefusal RefusalFor(const GURL& url, std::u16string_view link_text);

// Whether the address is of a page to sign in ("/login", "accounts.…").
bool IsSignInAddress(const GURL& url);

}  // namespace bro::ai

#endif  // BRO_BROWSER_AI_LINK_SAFETY_H_
