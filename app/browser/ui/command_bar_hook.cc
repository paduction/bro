#include "bro/browser/ui/command_bar_hook.h"

#include "base/containers/flat_map.h"
#include "base/no_destructor.h"
#include "chrome/app/chrome_command_ids.h"

namespace bro {

namespace {

base::flat_map<BrowserWindowInterface*, CommandHandler>& Handlers() {
  static base::NoDestructor<
      base::flat_map<BrowserWindowInterface*, CommandHandler>>
      handlers;
  return *handlers;
}

}  // namespace

void SetCommandHandler(BrowserWindowInterface* window,
                       CommandHandler handler) {
  if (handler) {
    Handlers()[window] = std::move(handler);
  } else {
    Handlers().erase(window);
  }
}

bool RunCommand(BrowserWindowInterface* window, int command_id) {
  auto it = Handlers().find(window);
  return it != Handlers().end() && it->second.Run(command_id);
}

bool IsBroCommand(int command_id) {
  return command_id >= IDC_BRO_FIRST && command_id <= IDC_BRO_LAST;
}

bool ShowCommandBar(BrowserWindowInterface* window) {
  return RunCommand(window, IDC_BRO_COMMAND_BAR);
}

}  // namespace bro
