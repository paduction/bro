#include "bro/browser/ui/default_browser_hook.h"

#include <utility>

#include "base/no_destructor.h"

namespace bro {

namespace {

DefaultBrowserPromptHandler& Handler() {
  static base::NoDestructor<DefaultBrowserPromptHandler> handler;
  return *handler;
}

DefaultBrowserPromptHandler& PdfHandler() {
  static base::NoDestructor<DefaultBrowserPromptHandler> handler;
  return *handler;
}

}  // namespace

void SetDefaultBrowserPromptHandler(DefaultBrowserPromptHandler handler) {
  Handler() = std::move(handler);
}

bool HasDefaultBrowserPromptHandler() {
  return !Handler().is_null();
}

bool ShowDefaultBrowserPrompt(base::OnceClosure declined) {
  return Handler() && Handler().Run(std::move(declined));
}

void SetDefaultPdfPromptHandler(DefaultBrowserPromptHandler handler) {
  PdfHandler() = std::move(handler);
}

bool ShowDefaultPdfPrompt(base::OnceClosure declined) {
  return PdfHandler() && PdfHandler().Run(std::move(declined));
}

}  // namespace bro
