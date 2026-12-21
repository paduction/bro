#include "bro/browser/ui/invite_code.h"

#include <algorithm>

#include "base/rand_util.h"
#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "url/gurl.h"

namespace bro::invites {

namespace {

constexpr std::string_view kAlphabet = "abcdefghjkmnpqrstuvwxyz23456789";
constexpr size_t kLength = 10;
constexpr std::string_view kPath = "/i/";
constexpr std::string_view kMark = "-i-";

}  // namespace

std::string NewCode() {
  std::string code;
  while (code.size() < kLength) {
    code += kAlphabet[base::RandGenerator(kAlphabet.size())];
  }
  return code;
}

bool IsCode(std::string_view code) {
  return code.size() == kLength && std::ranges::all_of(code, [](char c) {
           return kAlphabet.contains(c);
         });
}

GURL LinkFor(const GURL& site, std::string_view code) {
  return site.Resolve(base::StrCat({kPath, code}));
}

std::string CodeInLink(const GURL& site, const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS() || url.host() != site.host() ||
      url.EffectiveIntPort() != site.EffectiveIntPort()) {
    return std::string();
  }
  std::string_view path = url.path();
  if (!base::StartsWith(path, kPath)) {
    return std::string();
  }
  path.remove_prefix(kPath.size());
  if (path.ends_with('/')) {
    path.remove_suffix(1);
  }
  return IsCode(path) ? std::string(path) : std::string();
}

std::string CodeInFileName(std::string_view name) {
  if (!base::StartsWith(name, "Bro-") ||
      !base::EndsWith(name, ".dmg", base::CompareCase::INSENSITIVE_ASCII)) {
    return std::string();
  }
  const size_t mark = name.rfind(kMark);
  if (mark == std::string_view::npos) {
    return std::string();
  }
  const std::string_view rest = name.substr(mark + kMark.size());
  const std::string_view code = rest.substr(0, kLength);
  // Followed by the extension, or what tells two downloads apart.
  return IsCode(code) && !base::IsAsciiAlphaNumeric(rest[kLength])
             ? std::string(code)
             : std::string();
}

}  // namespace bro::invites
