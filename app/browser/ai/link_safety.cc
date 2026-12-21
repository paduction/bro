#include "bro/browser/ai/link_safety.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "base/containers/fixed_flat_set.h"
#include "base/i18n/case_conversion.h"
#include "base/strings/escape.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "net/base/url_util.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace bro::ai {

namespace {

// Written without separators: "log-out" and "log_out" are "logout" here.
constexpr auto kActions = base::MakeFixedFlatSet<std::string_view>({
    "abonner",      "accept",       "accepter",     "activate",
    "activation",   "activer",      "addtocart",    "annuler",
    "approve",      "authorize",    "buy",          "cancel",
    "checkout",     "click",        "confirm",      "confirmer",
    "deactivate",   "decline",      "deconnecter",  "deconnexion",
    "delete",       "desabonnement", "desabonner",  "desactiver",
    "desinscription", "desinscrire", "destroy",     "disable",
    "disconnect",   "downvote",     "enable",       "erase",
    "invitation",   "invite",       "logoff",       "logout",
    "magiclink",    "optin",        "optout",       "paiement",
    "pay",          "payer",        "payment",      "purchase",
    "refuse",       "refuser",      "reject",       "remove",
    "resetpassword", "resilier",    "revoke",       "rsvp",
    "signoff",      "signout",      "subscribe",    "supprimer",
    "track",        "trk",          "unfollow",     "unsub",
    "unsubscribe",  "upvote",       "validate",     "valider",
    "verify",       "vote",
});

// Parameters that carry a code, whatever it is worth.
constexpr auto kSecretNames = base::MakeFixedFlatSet<std::string_view>({
    "accesstoken", "apikey",   "auth",      "authkey",   "authtoken",
    "code",        "credential", "csrf",    "hmac",      "idtoken",
    "jwt",         "key",      "magic",     "nonce",     "oobcode",
    "otp",         "pass",     "passcode",  "password",  "pwd",
    "resettoken",  "secret",   "session",   "sessionid", "sid",
    "sig",         "signature", "ticket",   "token",     "xamzsignature",
});

// Where one signs in.
constexpr auto kSignIn = base::MakeFixedFlatSet<std::string_view>({
    "accounts", "auth",   "authenticate", "authentification", "connexion",
    "identification", "login", "logon",   "oauth",    "seconnecter",
    "signin",   "sso",
});

constexpr size_t kMaxLength = 2000;

// The words of `text` (lower case, accents of the usual French words taken
// off), split at all that is not a letter or a digit.
std::vector<std::string> Words(std::u16string_view text) {
  const std::u16string lower = base::i18n::ToLower(text);
  std::vector<std::string> words;
  std::string word;
  auto flush = [&] {
    if (!word.empty()) {
      words.push_back(std::exchange(word, std::string()));
    }
  };
  for (const char16_t c : lower) {
    if (base::IsAsciiAlphaNumeric(c)) {
      word += static_cast<char>(c);
    } else if (c == u'é' || c == u'è' || c == u'ê') {
      word += 'e';
    } else if (c == u'à' || c == u'â') {
      word += 'a';
    } else {
      flush();
    }
  }
  flush();
  return words;
}

// "sign-out", "do_sign_out", "delete": a few words, one of which acts (or two
// together). More words are a title ("how-to-delete-a-file-on-mac"), unless
// `any_length`.
bool NamesAction(const std::vector<std::string>& words, bool any_length) {
  if (words.empty() || (!any_length && words.size() > 3)) {
    return false;
  }
  for (size_t i = 0; i < words.size(); ++i) {
    std::string joined;
    for (size_t j = i; j < words.size() && j < i + 3; ++j) {
      joined += words[j];
      if (kActions.contains(joined)) {
        return true;
      }
    }
  }
  return false;
}

// A long run of letters and digits mixed, as no word is: a code, a key.
bool HasCode(std::string_view text) {
  size_t run = 0;
  bool letter = false;
  bool digit = false;
  for (size_t i = 0; i <= text.size(); ++i) {
    if (i < text.size() && base::IsAsciiAlphaNumeric(text[i])) {
      ++run;
      letter |= base::IsAsciiAlpha(text[i]);
      digit |= base::IsAsciiDigit(text[i]);
      continue;
    }
    if (run >= 24 && letter && digit) {
      return true;
    }
    run = 0;
    letter = digit = false;
  }
  return false;
}

std::u16string Unescaped(std::string_view text) {
  return base::UTF8ToUTF16(base::UnescapeURLComponent(
      text, base::UnescapeRule::SPACES |
                base::UnescapeRule::PATH_SEPARATORS |
                base::UnescapeRule::URL_SPECIAL_CHARS_EXCEPT_PATH_SEPARATORS));
}

std::string Joined(const std::vector<std::string>& words) {
  return base::JoinString(words, "");
}

}  // namespace

bool IsPublicWebAddress(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.has_username() ||
      url.has_password() || url.spec().size() > kMaxLength) {
    return false;
  }
  // The router's and other devices' pages are often on their own port.
  if (url.EffectiveIntPort() != (url.SchemeIs(url::kHttpsScheme) ? 443 : 80)) {
    return false;
  }
  // IsHostnameNonUnique: names without a known ending ("nas", "imprimante"),
  // ".local" and private IP addresses.
  return !url.HostIsIPAddress() && !net::IsLocalhost(url) &&
         !net::IsHostnameNonUnique(url.host());
}

LinkRefusal RefusalFor(const GURL& url, std::u16string_view link_text) {
  if (!IsPublicWebAddress(url)) {
    return LinkRefusal::kNotPublic;
  }
  // "Se désabonner", "Supprimer": a button's few words, not a title.
  if (const std::vector<std::string> words = Words(link_text);
      NamesAction(words, /*any_length=*/false)) {
    return LinkRefusal::kActs;
  }
  // "click.example.com", "unsubscribe.example.com".
  if (NamesAction(Words(base::UTF8ToUTF16(url.host())), /*any_length=*/true)) {
    return LinkRefusal::kActs;
  }
  for (std::string_view segment :
       base::SplitStringPiece(url.path(), "/", base::TRIM_WHITESPACE,
                              base::SPLIT_WANT_NONEMPTY)) {
    if (NamesAction(Words(Unescaped(segment)), /*any_length=*/false)) {
      return LinkRefusal::kActs;
    }
    if (HasCode(segment)) {
      return LinkRefusal::kSecret;
    }
  }
  for (std::string_view pair :
       base::SplitStringPiece(url.query(), "&;", base::TRIM_WHITESPACE,
                              base::SPLIT_WANT_NONEMPTY)) {
    const size_t equal = pair.find('=');
    const std::string_view value =
        equal == std::string_view::npos ? std::string_view()
                                        : pair.substr(equal + 1);
    const std::vector<std::string> name =
        Words(Unescaped(pair.substr(0, equal)));
    if (NamesAction(name, /*any_length=*/true) ||
        NamesAction(Words(Unescaped(value)), /*any_length=*/false)) {
      return LinkRefusal::kActs;
    }
    // "token", "reset_token", "X-Amz-Signature".
    if (!value.empty() &&
        (kSecretNames.contains(Joined(name)) ||
         std::ranges::any_of(name, [](const std::string& word) {
           return word == "token" || word == "secret" || word == "signature" ||
                  word == "password" || word == "otp";
         }))) {
      return LinkRefusal::kSecret;
    }
    if (HasCode(value) ||
        base::Uuid::ParseCaseInsensitive(value).is_valid()) {
      return LinkRefusal::kSecret;
    }
  }
  return LinkRefusal::kNone;
}

bool IsSignInAddress(const GURL& url) {
  auto has_word = [](std::string_view part) {
    const std::vector<std::string> words = Words(Unescaped(part));
    if (words.size() > 3) {
      return false;  // A title.
    }
    return kSignIn.contains(Joined(words)) ||
           std::ranges::any_of(words, [](const std::string& word) {
             return kSignIn.contains(word);
           });
  };
  const std::vector<std::string_view> labels = base::SplitStringPiece(
      url.host(), ".", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  if (labels.size() > 2 && has_word(labels.front())) {
    return true;
  }
  return std::ranges::any_of(
      base::SplitStringPiece(url.path(), "/", base::TRIM_WHITESPACE,
                             base::SPLIT_WANT_NONEMPTY),
      has_word);
}

}  // namespace bro::ai
