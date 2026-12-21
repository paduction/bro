#ifndef BRO_BROWSER_UI_MCP_PAGE_TEXT_H_
#define BRO_BROWSER_UI_MCP_PAGE_TEXT_H_

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/values.h"

class GURL;

// What an AI assistant driving a page (mcp_page.h) is told of it, and what
// it may ask: the pure parts, apart from any page, for the unit tests.
namespace bro::mcp {

// A form field as the page describes it.
struct FieldInfo {
  FieldInfo();
  FieldInfo(const FieldInfo&);
  FieldInfo& operator=(const FieldInfo&);
  ~FieldInfo();

  std::string tag;           // "INPUT"
  std::string type;          // "password"
  std::string autocomplete;  // "cc-number"
  std::string name;
  std::string id;
  std::string label;  // Its labels, placeholder, title.
};

// From a page script's description ({tag, type, autocomplete…}).
FieldInfo FieldFromDict(const base::DictValue& dict);
// From a DevTools DOM.Node (nodeName, attributes: [name, value, …]), with
// its accessible name.
FieldInfo FieldFromNode(const base::DictValue& node, std::string_view label);

// The fields an assistant neither reads nor fills.
enum class Secret {
  kNone,
  kPassword,
  kOneTimeCode,
  kPaymentCard,
  // Bro could not tell: hidden like the others.
  kUnknown,
};
// Wide on purpose: a field wrongly hidden is a lesser harm than a password
// read.
Secret SecretOf(const FieldInfo& field);
// "password", "one-time code", "payment card", "private field".
const char* SecretName(Secret secret);

// 13 to 19 digits (spaces and dashes aside) with a card's checksum.
bool LooksLikeCardNumber(std::string_view text);

// `url` for the lists of requests and messages: no credentials, no
// fragment, the values of its query that look like keys replaced.
std::string RedactUrl(const GURL& url);

// The name an assistant gives itself, for Bro's windows: one short line
// ("claude-code" → "Claude Code"), or empty.
std::string ClientLabel(std::string_view name);

// References given to a page's elements: "d<document>e<node>". The document
// part tells a reference of a page since left.
struct Ref {
  int document = 0;
  int node = 0;
};
std::string MakeRef(int document, int node);
std::optional<Ref> ParseRef(std::string_view text);

// Adds an inner frame's accessibility tree to its page's, under the element
// that holds it (its backendDOMNodeId). `index` (from 1) keeps the frames'
// node ids apart.
void AddFrameNodes(base::ListValue& nodes,
                   base::ListValue frame_nodes,
                   int owner,
                   int index);

// The nodes (backendDOMNodeId) of a DevTools accessibility tree
// (Accessibility.getFullAXTree's nodes) that may hold a value, with their
// accessible names: their DOM nodes tell whether they are secret.
std::map<int, std::string> FieldNodes(const base::ListValue& nodes);

struct OutlineOptions {
  int document = 0;
  // Only what can be acted on, and the headings.
  bool interactive = false;
  size_t max_chars = 20000;
};
struct Outline {
  Outline();
  Outline(Outline&&);
  Outline& operator=(Outline&&);
  ~Outline();

  std::string text;
  // The nodes given a reference.
  std::vector<int> nodes;
  bool cut = false;
};
// The tree as indented lines: `- button "Save" [ref=d1e42] [disabled]`.
// A secret field says so, without its value.
Outline MakeOutline(const base::ListValue& nodes,
                    const std::map<int, Secret>& secrets,
                    const OutlineOptions& options);

// A key, alone or with modifiers: "Enter", "Shift+Tab", "Cmd+A", "é".
struct KeyPress {
  KeyPress();
  KeyPress(const KeyPress&);
  KeyPress& operator=(const KeyPress&);
  ~KeyPress();

  std::string key;   // DOM's key: "Enter", "a".
  std::string code;  // DOM's code: "KeyA"; empty when unknown.
  std::string text;  // What it types, if anything.
  int windows_key_code = 0;
  // DevTools' bits: Alt 1, Ctrl 2, Meta 4, Shift 8.
  int modifiers = 0;
  // The Mac's editing command for it ("SelectAll"), if any.
  std::string command;
  // It changes the focused field.
  bool edits = false;
};
// None for a key Bro doesn't know, nor for the clipboard's shortcuts.
std::optional<KeyPress> ParseKey(std::string_view combination);
// Input.dispatchKeyEvent's parameters, pressed or released.
base::DictValue KeyEvent(const KeyPress& press, bool down);

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_PAGE_TEXT_H_
