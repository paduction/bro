#include "bro/browser/ui/shortcut_actions.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/strings/utf_string_conversions.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/spaces_controller.h"
#include "chrome/app/chrome_command_ids.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "url/gurl.h"

namespace bro {

namespace {

// The Space at `index`, if there is one that isn't shown yet.
void GoToSpace(SpacesController* controller, size_t index) {
  const std::vector<spaces::Space>& spaces = controller->spaces();
  if (index < spaces.size() &&
      spaces[index].id != controller->active_space().id) {
    // A copy: the list may change as the Space does.
    const std::string id = spaces[index].id;
    controller->ActivateSpace(id);
  }
}

// `step` Spaces further, around the end.
void StepSpace(SpacesController* controller, int step) {
  const std::vector<spaces::Space>& spaces = controller->spaces();
  const auto shown = std::ranges::find(spaces, controller->active_space().id,
                                       &spaces::Space::id);
  if (shown == spaces.end()) {
    return;
  }
  const size_t count = spaces.size();
  const size_t index = static_cast<size_t>(shown - spaces.begin());
  GoToSpace(controller, (index + (step > 0 ? 1 : count - 1)) % count);
}

}  // namespace

bool RunShortcutAction(SpacesController* controller, int command_id) {
  if (command_id >= IDC_BRO_SPACE_1 && command_id <= IDC_BRO_SPACE_9) {
    GoToSpace(controller, static_cast<size_t>(command_id - IDC_BRO_SPACE_1));
    return true;
  }
  switch (command_id) {
    case IDC_BRO_NEXT_SPACE:
      StepSpace(controller, 1);
      return true;
    case IDC_BRO_PREVIOUS_SPACE:
      StepSpace(controller, -1);
      return true;
    case IDC_BRO_COPY_LINK:
      if (tabs::TabInterface* active = controller->ActiveTab()) {
        const GURL& url = active->GetContents()->GetVisibleURL();
        if (url.is_valid()) {
          ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
              .WriteText(base::UTF8ToUTF16(url.spec()));
        }
      }
      return true;
  }
  return false;
}

}  // namespace bro
