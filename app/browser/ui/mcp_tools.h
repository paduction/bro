#ifndef BRO_BROWSER_UI_MCP_TOOLS_H_
#define BRO_BROWSER_UI_MCP_TOOLS_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/values.h"

class Profile;

namespace tabs {
class TabInterface;
}  // namespace tabs

// The tools Bro offers AI assistants (mcp_server.h): reading the tabs, a
// page and the history; with actions allowed, opening, showing, closing and
// sorting tabs, and the Spaces. Acting in the pages is apart
// (mcp_control.h).
namespace bro::mcp {

// MCP's tools/list: the reading tools, and the actions with `actions`.
base::ListValue Tools(bool actions);

// MCP's tools/call: tool `name` with `arguments`, run for `profile`; `done`
// gets its text, and whether it failed.
using ToolDone = base::OnceCallback<void(std::string text, bool error)>;
void CallTool(Profile* profile,
              const std::string& name,
              const base::DictValue& arguments,
              bool actions,
              ToolDone done);

// For the tools of mcp_control.h: a tool's description, its arguments'
// schema, one of them.
base::DictValue Tool(const char* name,
                     const char* title,
                     const char* description,
                     base::DictValue schema,
                     bool read_only,
                     bool destructive = false);
base::DictValue Schema(base::DictValue properties,
                       std::vector<std::string> required = {});
base::DictValue Property(const char* type, const char* description);

// The tab `id` (list_tabs) of `profile`, never a private one; null without.
tabs::TabInterface* TabOf(Profile* profile, const base::Value* id);

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_TOOLS_H_
