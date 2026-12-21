#include "bro/browser/ui/search_shortcut.h"

#include "base/i18n/case_conversion.h"
#include "base/strings/string_util.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_data.h"
#include "components/search_engines/template_url_service.h"
#include "components/search_engines/template_url_starter_pack_data.h"

namespace bro {

std::optional<ShortcutSearch> FindShortcutSearch(Profile* profile,
                                                 std::u16string_view typed) {
  const size_t space = typed.find(u' ');
  if (space == std::u16string_view::npos || space == 0) {
    return std::nullopt;
  }
  const std::u16string terms(
      base::TrimWhitespace(typed.substr(space), base::TRIM_ALL));
  TemplateURLService* service =
      TemplateURLServiceFactory::GetForProfile(profile);
  if (terms.empty() || !service) {
    return std::nullopt;
  }
  const TemplateURL* engine = service->GetTemplateURLForKeyword(
      base::i18n::ToLower(typed.substr(0, space)));
  // Only the user's own: "google.com chats" stays an ordinary search. One
  // that sends a form needs more than an address.
  if (!engine || engine->type() != TemplateURL::NORMAL ||
      engine->prepopulate_id() > 0 ||
      engine->starter_pack_id() !=
          template_url_starter_pack_data::StarterPackId::kNone ||
      engine->is_active() != TemplateURLData::ActiveStatus::kTrue ||
      !engine->search_url_post_params().empty() ||
      !engine->url_ref().SupportsReplacement(service->search_terms_data())) {
    return std::nullopt;
  }
  ShortcutSearch search{engine->short_name(), terms,
                        GURL(engine->url_ref().ReplaceSearchTerms(
                            TemplateURLRef::SearchTermsArgs(terms),
                            service->search_terms_data()))};
  if (!search.url.is_valid() || !search.url.SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return search;
}

}  // namespace bro
