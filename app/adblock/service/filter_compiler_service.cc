#include "bro/adblock/service/filter_compiler_service.h"

#include <utility>

#include "base/containers/span.h"
#include "base/strings/string_view_util.h"
#include "bro/adblock/compiler/filter_compiler.h"

namespace bro::adblock {

namespace {

std::string_view TextOf(const mojo_base::BigBuffer& buffer) {
  return base::as_string_view(base::span<const uint8_t>(buffer));
}

mojom::CompiledRulesPtr ToMojom(CompiledFilters filters) {
  auto rules = mojom::CompiledRules::New();
  rules->network = mojo_base::BigBuffer(base::as_byte_span(filters.network));
  rules->cosmetic = mojo_base::BigBuffer(base::as_byte_span(filters.cosmetic));
  rules->understood = filters.understood;
  rules->rejected_lines = std::move(filters.rejected_lines);
  return rules;
}

}  // namespace

FilterCompilerService::FilterCompilerService(
    mojo::PendingReceiver<mojom::FilterCompiler> receiver)
    : receiver_(this, std::move(receiver)) {}

FilterCompilerService::~FilterCompilerService() = default;

void FilterCompilerService::CompileLists(
    std::vector<mojom::FilterListPtr> lists,
    CompileListsCallback callback) {
  std::vector<FilterListText> texts;
  for (const mojom::FilterListPtr& list : lists) {
    texts.push_back({TextOf(list->text), list->trackers});
  }
  std::move(callback).Run(ToMojom(adblock::CompileLists(texts)));
}

void FilterCompilerService::CompileUserFilters(
    mojo_base::BigBuffer text,
    CompileUserFiltersCallback callback) {
  std::move(callback).Run(ToMojom(adblock::CompileUserFilters(TextOf(text))));
}

}  // namespace bro::adblock
