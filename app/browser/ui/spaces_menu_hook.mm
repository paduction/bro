#include "bro/browser/ui/spaces_menu_hook.h"

#include <utility>

#include "base/no_destructor.h"

namespace bro {

namespace {

SpacesMenuFiller& Filler() {
  static base::NoDestructor<SpacesMenuFiller> filler;
  return *filler;
}

}  // namespace

void SetSpacesMenuFiller(SpacesMenuFiller filler) {
  Filler() = std::move(filler);
}

bool MaybeFillSpacesMenu(NSMenu* menu) {
  if (!Filler()) {
    return false;
  }
  Filler().Run(menu);
  return true;
}

}  // namespace bro
