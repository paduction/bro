#include "bro/browser/ui/mcp_page_text.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/containers/span.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversion_utils.h"
#include "url/gurl.h"

namespace bro::mcp {

namespace {

constexpr size_t kMaxName = 160;
constexpr size_t kMaxValue = 300;
constexpr size_t kMaxUrl = 300;
// A page can nest without end.
constexpr int kMaxDepth = 200;

std::string StringOf(const base::DictValue& dict, std::string_view key) {
  const std::string* value = dict.FindString(key);
  return value ? *value : std::string();
}

// One line, at most `max` bytes.
std::string Line(std::string_view text, size_t max) {
  std::string line = base::CollapseWhitespaceASCII(
      text, /*trim_sequences_with_line_breaks=*/false);
  if (line.size() > max) {
    line = base::StrCat({base::TruncateUTF8ToByteSize(line, max), "…"});
  }
  return line;
}

std::string Quoted(std::string_view text, size_t max) {
  std::string line = Line(text, max);
  base::ReplaceSubstringsAfterOffset(&line, 0, "\"", "'");
  return base::StrCat({"\"", line, "\""});
}

// "cardNumber_2" → "cardnumber2".
std::string Squeezed(std::string_view text) {
  std::string result;
  for (const char c : text) {
    if (base::IsAsciiAlphaNumeric(c)) {
      result += base::ToLowerASCII(c);
    }
  }
  return result;
}

// "userOtp-code" → "user", "otp", "code".
std::vector<std::string> Words(std::string_view text) {
  std::vector<std::string> words(1);
  char last = ' ';
  for (const char c : text) {
    if (!base::IsAsciiAlphaNumeric(c) ||
        (base::IsAsciiUpper(c) && base::IsAsciiLower(last))) {
      words.emplace_back();
    }
    if (base::IsAsciiAlphaNumeric(c)) {
      words.back() += base::ToLowerASCII(c);
    }
    last = c;
  }
  std::erase(words, std::string());
  return words;
}

bool ContainsAny(std::string_view text,
                 base::span<const std::string_view> parts) {
  return std::ranges::any_of(
      parts, [&](std::string_view part) { return text.contains(part); });
}

bool HasAny(const std::vector<std::string>& words,
            base::span<const std::string_view> wanted) {
  return std::ranges::any_of(wanted, [&](std::string_view word) {
    return std::ranges::contains(words, word);
  });
}

// An AXValue's value, as text.
std::string AxString(const base::DictValue* value) {
  const base::Value* inner = value ? value->Find("value") : nullptr;
  if (!inner) {
    return std::string();
  }
  if (inner->is_string()) {
    return inner->GetString();
  }
  if (inner->is_bool()) {
    return inner->GetBool() ? "true" : "false";
  }
  if (inner->is_int()) {
    return base::NumberToString(inner->GetInt());
  }
  if (inner->is_double()) {
    return base::NumberToString(inner->GetDouble());
  }
  return std::string();
}

std::string RoleOf(const base::DictValue& node) {
  return AxString(node.FindDict("role"));
}

std::string NameOf(const base::DictValue& node) {
  return AxString(node.FindDict("name"));
}

std::string PropertyOf(const base::DictValue& node, std::string_view name) {
  const base::ListValue* properties = node.FindList("properties");
  if (!properties) {
    return std::string();
  }
  for (const base::Value& property : *properties) {
    const base::DictValue* dict = property.GetIfDict();
    if (dict && StringOf(*dict, "name") == name) {
      return AxString(dict->FindDict("value"));
    }
  }
  return std::string();
}

bool IsFieldRole(std::string_view role) {
  static constexpr std::string_view kRoles[] = {
      "textbox",  "searchbox", "combobox",      "spinbutton",
      "slider",   "Date",      "DateTime",      "InputTime",
      "ColorWell", "listbox",  "ComboBoxSelect"};
  return std::ranges::contains(kRoles, role);
}

bool IsInteractiveRole(std::string_view role) {
  static constexpr std::string_view kRoles[] = {
      "button",   "link",     "checkbox",         "radio",
      "switch",   "tab",      "menuitem",         "menuitemcheckbox",
      "menuitemradio", "option", "treeitem",      "DisclosureTriangle",
      "PopUpButton",   "ToggleButton"};
  return IsFieldRole(role) || std::ranges::contains(kRoles, role);
}

// Says nothing by itself: its children take its place.
bool IsPlainRole(std::string_view role) {
  static constexpr std::string_view kRoles[] = {
      "",          "none",        "generic",     "presentation",
      "paragraph", "RootWebArea", "WebArea",     "LayoutTable",
      "LayoutTableRow", "LayoutTableCell", "Section", "LabelText",
      "rowgroup",  "MenuListPopup", "strong",    "emphasis",
      "Abbr",      "Pre",         "SvgRoot",     "FlexibleBox"};
  return std::ranges::contains(kRoles, role);
}

// Writes MakeOutline()'s lines.
class OutlineWriter {
 public:
  OutlineWriter(const base::ListValue& nodes,
                const std::map<int, Secret>& secrets,
                const OutlineOptions& options)
      : secrets_(secrets), options_(options) {
    for (const base::Value& value : nodes) {
      if (const base::DictValue* node = value.GetIfDict()) {
        // A node can come twice: the first is as good.
        by_id_.emplace(StringOf(*node, "nodeId"), node);
        if (!root_) {
          root_ = node;
        }
      }
    }
  }

  Outline Write() {
    if (root_) {
      Visit(*root_, 0, 0, std::string());
    }
    return std::move(outline_);
  }

 private:
  void Visit(const base::DictValue& node,
             int depth,
             int indent,
             const std::string& said) {
    if (depth > kMaxDepth || outline_.cut ||
        !seen_.insert(StringOf(node, "nodeId")).second) {
      return;
    }
    const std::string role = RoleOf(node);
    if (role == "InlineTextBox" || role == "LineBreak" ||
        role == "ListMarker") {
      return;
    }
    if (node.FindBool("ignored").value_or(false)) {
      VisitChildren(node, depth, indent, said);
      return;
    }
    const std::string name = NameOf(node);
    if (role == "StaticText") {
      const std::string text = Line(name, kMaxValue);
      // What the element around it is called already.
      if (!options_.interactive && !text.empty() && !said.contains(text)) {
        Add(indent, base::StrCat({"- text ", Quoted(text, kMaxValue)}));
      }
      return;
    }
    // An editable element's own parts say they are too: the outermost is the
    // field, the rest its content.
    const std::string editable =
        in_rich_text_ ? std::string() : PropertyOf(node, "editable");
    const bool rich = editable == "richtext";
    const bool field = IsFieldRole(role) || !editable.empty();
    if (!field && IsPlainRole(role) &&
        (name.empty() || role == "RootWebArea" || role == "LabelText" ||
         role == "MenuListPopup")) {
      VisitChildren(node, depth, indent, said);
      return;
    }
    const bool shown =
        !options_.interactive || field || IsInteractiveRole(role) ||
        role == "heading" || role == "Iframe" || role == "IframePresentational";
    if (!shown) {
      VisitChildren(node, depth, indent, said);
      return;
    }

    const int id = node.FindInt("backendDOMNodeId").value_or(0);
    const auto secret = secrets_->find(id);
    const bool hidden =
        secret != secrets_->end() && secret->second != Secret::kNone;
    std::string line =
        base::StrCat({"- ", field && IsPlainRole(role) ? "textbox" : role});
    if (!name.empty()) {
      // A field without a label may be called after its own content.
      if (hidden && name == AxString(node.FindDict("value"))) {
        line += " (unnamed)";
      } else {
        base::StrAppend(&line, {" ", Quoted(name, kMaxName)});
      }
    }
    if (id > 0) {
      base::StrAppend(&line, {" [ref=", MakeRef(options_.document, id), "]"});
    }
    for (const char* flag : {"disabled", "focused", "required", "readonly",
                             "selected", "modal"}) {
      if (PropertyOf(node, flag) == "true") {
        base::StrAppend(&line, {" [", flag, "]"});
      }
    }
    for (const char* state : {"checked", "pressed", "expanded"}) {
      const std::string value = PropertyOf(node, state);
      if (!value.empty()) {
        base::StrAppend(&line, {" [", state, value == "true" ? "" : "=",
                                value == "true" ? "" : value, "]"});
      }
    }
    if (const std::string level = PropertyOf(node, "level");
        !level.empty() && role == "heading") {
      base::StrAppend(&line, {" [level=", level, "]"});
    }
    if (hidden) {
      base::StrAppend(&line, {" [", SecretName(secret->second),
                              ": hidden, only the user fills it]"});
    } else if (field) {
      const std::string value = AxString(node.FindDict("value"));
      if (LooksLikeCardNumber(value)) {
        line += " [payment card: hidden]";
      } else if (!value.empty()) {
        base::StrAppend(&line, {": ", Quoted(value, kMaxValue)});
      }
    } else if (role == "link" && !options_.interactive) {
      const GURL url(PropertyOf(node, "url"));
      if (url.SchemeIsHTTPOrHTTPS()) {
        base::StrAppend(&line, {" → ", Line(RedactUrl(url), 120)});
      }
    }
    if (!Add(indent, line)) {
      return;
    }
    if (id > 0) {
      outline_.nodes.push_back(id);
    }
    // A field's children are its content again; a list's are its options.
    if (rich && !hidden) {
      in_rich_text_ = true;
      VisitChildren(node, depth, indent + 1,
                    AxString(node.FindDict("value")));
      in_rich_text_ = false;
      return;
    }
    if (hidden || (field && role != "combobox" && role != "listbox" &&
                   role != "ComboBoxSelect")) {
      return;
    }
    VisitChildren(node, depth, options_.interactive ? indent : indent + 1,
                  Line(name, 4 * kMaxName));
  }

  void VisitChildren(const base::DictValue& node,
                     int depth,
                     int indent,
                     const std::string& said) {
    const base::ListValue* children = node.FindList("childIds");
    if (!children) {
      return;
    }
    for (const base::Value& child : *children) {
      if (!child.is_string()) {
        continue;
      }
      if (auto it = by_id_.find(child.GetString()); it != by_id_.end()) {
        Visit(*it->second, depth + 1, indent, said);
      }
    }
  }

  bool Add(int indent, const std::string& line) {
    const size_t spaces = 2 * static_cast<size_t>(std::min(indent, 20));
    if (outline_.text.size() + spaces + line.size() + 1 > options_.max_chars) {
      outline_.cut = true;
      return false;
    }
    outline_.text.append(spaces, ' ');
    outline_.text += line;
    outline_.text += '\n';
    return true;
  }

  const raw_ref<const std::map<int, Secret>> secrets_;
  const OutlineOptions options_;
  std::map<std::string, raw_ptr<const base::DictValue>> by_id_;
  raw_ptr<const base::DictValue> root_ = nullptr;
  std::set<std::string> seen_;
  bool in_rich_text_ = false;
  Outline outline_;
};

// A named key: its names, DOM's key and code, its Windows code, what it
// types, whether it changes a field.
struct NamedKey {
  std::string_view name;  // Lower case.
  const char* key;
  const char* code;
  int windows_key_code;
  const char* text;
  bool edits;
};
constexpr NamedKey kNamedKeys[] = {
    {"enter", "Enter", "Enter", 13, "\r", false},
    {"return", "Enter", "Enter", 13, "\r", false},
    {"tab", "Tab", "Tab", 9, "", false},
    {"escape", "Escape", "Escape", 27, "", false},
    {"esc", "Escape", "Escape", 27, "", false},
    {"space", " ", "Space", 32, " ", true},
    {"backspace", "Backspace", "Backspace", 8, "", true},
    {"delete", "Delete", "Delete", 46, "", true},
    {"arrowup", "ArrowUp", "ArrowUp", 38, "", false},
    {"up", "ArrowUp", "ArrowUp", 38, "", false},
    {"arrowdown", "ArrowDown", "ArrowDown", 40, "", false},
    {"down", "ArrowDown", "ArrowDown", 40, "", false},
    {"arrowleft", "ArrowLeft", "ArrowLeft", 37, "", false},
    {"left", "ArrowLeft", "ArrowLeft", 37, "", false},
    {"arrowright", "ArrowRight", "ArrowRight", 39, "", false},
    {"right", "ArrowRight", "ArrowRight", 39, "", false},
    {"home", "Home", "Home", 36, "", false},
    {"end", "End", "End", 35, "", false},
    {"pageup", "PageUp", "PageUp", 33, "", false},
    {"pagedown", "PageDown", "PageDown", 34, "", false},
};

constexpr int kAlt = 1;
constexpr int kCtrl = 2;
constexpr int kMeta = 4;
constexpr int kShift = 8;

// On the Mac, editing keys reach a page as commands AppKit finds: the ones
// for the keys an assistant presses. Never the clipboard's: what the user
// copied is theirs.
struct EditCommand {
  int modifiers;
  std::string_view key;
  const char* command;
};
constexpr EditCommand kEditCommands[] = {
    {0, "Backspace", "DeleteBackward"},
    {0, "Delete", "DeleteForward"},
    {0, "ArrowUp", "MoveUp"},
    {0, "ArrowDown", "MoveDown"},
    {0, "ArrowLeft", "MoveLeft"},
    {0, "ArrowRight", "MoveRight"},
    {kShift, "ArrowUp", "MoveUpAndModifySelection"},
    {kShift, "ArrowDown", "MoveDownAndModifySelection"},
    {kShift, "ArrowLeft", "MoveLeftAndModifySelection"},
    {kShift, "ArrowRight", "MoveRightAndModifySelection"},
    {kAlt, "Backspace", "DeleteWordBackward"},
    {kAlt, "ArrowLeft", "MoveWordLeft"},
    {kAlt, "ArrowRight", "MoveWordRight"},
    {kMeta, "Backspace", "DeleteToBeginningOfLine"},
    {kMeta, "ArrowLeft", "MoveToLeftEndOfLine"},
    {kMeta, "ArrowRight", "MoveToRightEndOfLine"},
    {kMeta, "ArrowUp", "MoveToBeginningOfDocument"},
    {kMeta, "ArrowDown", "MoveToEndOfDocument"},
    {kMeta, "a", "SelectAll"},
    {kMeta, "z", "Undo"},
    {kMeta | kShift, "Z", "Redo"},
};

}  // namespace

FieldInfo::FieldInfo() = default;
FieldInfo::FieldInfo(const FieldInfo&) = default;
FieldInfo& FieldInfo::operator=(const FieldInfo&) = default;
FieldInfo::~FieldInfo() = default;

Outline::Outline() = default;
Outline::Outline(Outline&&) = default;
Outline& Outline::operator=(Outline&&) = default;
Outline::~Outline() = default;

KeyPress::KeyPress() = default;
KeyPress::KeyPress(const KeyPress&) = default;
KeyPress& KeyPress::operator=(const KeyPress&) = default;
KeyPress::~KeyPress() = default;

FieldInfo FieldFromDict(const base::DictValue& dict) {
  FieldInfo field;
  field.tag = StringOf(dict, "tag");
  field.type = StringOf(dict, "type");
  field.autocomplete = StringOf(dict, "autocomplete");
  field.name = StringOf(dict, "name");
  field.id = StringOf(dict, "id");
  field.label = StringOf(dict, "label");
  return field;
}

FieldInfo FieldFromNode(const base::DictValue& node, std::string_view label) {
  FieldInfo field;
  field.tag = StringOf(node, "nodeName");
  field.label = std::string(label);
  const base::ListValue* attributes = node.FindList("attributes");
  if (!attributes) {
    return field;
  }
  for (size_t i = 0; i + 1 < attributes->size(); i += 2) {
    if (!(*attributes)[i].is_string() || !(*attributes)[i + 1].is_string()) {
      continue;
    }
    const std::string name = base::ToLowerASCII((*attributes)[i].GetString());
    const std::string& value = (*attributes)[i + 1].GetString();
    if (name == "type") {
      field.type = value;
    } else if (name == "autocomplete") {
      field.autocomplete = value;
    } else if (name == "name") {
      field.name = value;
    } else if (name == "id") {
      field.id = value;
    } else if (name == "placeholder" || name == "aria-label" ||
               name == "title") {
      base::StrAppend(&field.label, {" ", value});
    }
  }
  return field;
}

Secret SecretOf(const FieldInfo& field) {
  const std::string type = base::ToLowerASCII(field.type);
  if (type == "password") {
    return Secret::kPassword;
  }
  for (const std::string& token : base::SplitString(
           base::ToLowerASCII(field.autocomplete), " ", base::TRIM_WHITESPACE,
           base::SPLIT_WANT_NONEMPTY)) {
    if (token == "current-password" || token == "new-password") {
      return Secret::kPassword;
    }
    if (token == "one-time-code") {
      return Secret::kOneTimeCode;
    }
    if (token.starts_with("cc-")) {
      return Secret::kPaymentCard;
    }
  }
  // Not a field one types a secret in, whatever its name.
  static constexpr std::string_view kOtherTypes[] = {
      "button", "checkbox", "color", "file",  "image",
      "radio",  "range",    "reset", "submit"};
  if (std::ranges::contains(kOtherTypes, type)) {
    return Secret::kNone;
  }

  static constexpr std::string_view kPasswordNames[] = {
      "password", "passwd", "motdepasse", "passwort", "passphrase",
      "contrasena"};
  static constexpr std::string_view kPasswordWords[] = {"pwd", "mdp", "pass"};
  static constexpr std::string_view kPasswordLabels[] = {
      "password", "mot de passe", "passwort", "contraseña"};
  static constexpr std::string_view kCodeNames[] = {
      "onetimecode", "verificationcode", "verifycode",  "smscode",
      "authcode",    "codeverification", "twofactor",   "confirmationcode",
      "onetimepass", "codesms",          "passcode",    "pincode"};
  static constexpr std::string_view kCodeWords[] = {"otp", "totp", "2fa",
                                                    "mfa", "tan",  "pin"};
  static constexpr std::string_view kCodeLabels[] = {
      "verification code",   "code de vérification",  "one-time",
      "code à usage unique", "authentication code",   "code d'authentification",
      "code d’authentification", "code sms",          "sms code",
      "6-digit code",        "code à 6 chiffres",     "code de confirmation",
      "passcode"};
  static constexpr std::string_view kCardNames[] = {
      "cardnumber", "ccnumber",   "ccnum",         "cardno",
      "cardnum",    "creditcard", "numerocarte",   "numcarte",
      "cardcvc",    "cardcvv",    "cardexp",       "ccexp",
      "cardcode",   "securitycode", "cryptogramme"};
  static constexpr std::string_view kCardWords[] = {"cvc", "cvv", "cvc2",
                                                    "cvv2", "csc", "iban"};
  static constexpr std::string_view kCardLabels[] = {
      "card number",      "numéro de carte", "numéro de la carte",
      "numero de carte",  "cvc",             "cvv",
      "cryptogramme",     "security code",   "code de sécurité",
      "credit card",      "carte bancaire"};

  const std::string label = base::ToLowerASCII(field.label);
  for (const std::string& raw : {field.name, field.id}) {
    const std::string squeezed = Squeezed(raw);
    const std::vector<std::string> words = Words(raw);
    if (ContainsAny(squeezed, kCardNames) || HasAny(words, kCardWords)) {
      return Secret::kPaymentCard;
    }
    if (ContainsAny(squeezed, kCodeNames) || HasAny(words, kCodeWords)) {
      return Secret::kOneTimeCode;
    }
    if (ContainsAny(squeezed, kPasswordNames) ||
        HasAny(words, kPasswordWords)) {
      return Secret::kPassword;
    }
  }
  if (ContainsAny(label, kCardLabels)) {
    return Secret::kPaymentCard;
  }
  if (ContainsAny(label, kCodeLabels)) {
    return Secret::kOneTimeCode;
  }
  if (ContainsAny(label, kPasswordLabels)) {
    return Secret::kPassword;
  }
  return Secret::kNone;
}

const char* SecretName(Secret secret) {
  switch (secret) {
    case Secret::kNone:
      return "";
    case Secret::kPassword:
      return "password";
    case Secret::kOneTimeCode:
      return "one-time code";
    case Secret::kPaymentCard:
      return "payment card";
    case Secret::kUnknown:
      return "private field";
  }
}

bool LooksLikeCardNumber(std::string_view text) {
  std::vector<int> digits;
  for (const char c : text) {
    if (base::IsAsciiDigit(c)) {
      digits.push_back(c - '0');
    } else if (c != ' ' && c != '-') {
      return false;
    }
  }
  if (digits.size() < 13 || digits.size() > 19) {
    return false;
  }
  int sum = 0;
  for (size_t i = 0; i < digits.size(); ++i) {
    int digit = digits[digits.size() - 1 - i];
    if (i % 2 == 1) {
      digit *= 2;
      digit = digit > 9 ? digit - 9 : digit;
    }
    sum += digit;
  }
  return sum % 10 == 0;
}

std::string RedactUrl(const GURL& url) {
  if (!url.is_valid()) {
    return std::string();
  }
  // data:, blob:…: their kind is enough.
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsWSOrWSS()) {
    return base::StrCat({url.scheme(), ":…"});
  }
  GURL::Replacements replacements;
  replacements.ClearUsername();
  replacements.ClearPassword();
  replacements.ClearRef();
  replacements.ClearQuery();
  std::string result = url.ReplaceComponents(replacements).spec();

  static constexpr std::string_view kKeyParts[] = {
      "token", "secret", "passw", "apikey", "signature", "credential",
      "session", "accesskey", "authoriz"};
  static constexpr std::string_view kKeyWords[] = {
      "key", "auth", "sid", "sig",   "jwt",   "code",  "otp",
      "pwd", "pass", "ticket", "state", "nonce", "hash"};
  char separator = '?';
  const std::string query(url.query());
  for (const std::string_view part : base::SplitStringPiece(
           query, "&", base::KEEP_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const size_t equal = part.find('=');
    const std::string_view name = part.substr(0, equal);
    std::string_view value =
        equal == std::string_view::npos ? std::string_view()
                                        : part.substr(equal + 1);
    // Long values are keys more often than words.
    const bool secret = !value.empty() &&
                        (value.size() >= 40 ||
                         ContainsAny(Squeezed(name), kKeyParts) ||
                         HasAny(Words(name), kKeyWords));
    result += separator;
    separator = '&';
    result += name;
    if (equal != std::string_view::npos) {
      base::StrAppend(&result, {"=", secret ? std::string_view("…") : value});
    }
  }
  return Line(result, kMaxUrl);
}

std::string ClientLabel(std::string_view name) {
  // It comes from the assistant: no control characters, no line breaks.
  std::string clean;
  for (const char c : name) {
    clean += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
  }
  if (!base::IsStringUTF8(clean)) {
    return std::string();
  }
  clean = Line(clean, 32);
  const std::string lower = base::ToLowerASCII(clean);
  static constexpr std::pair<std::string_view, std::string_view> kKnown[] = {
      {"claude-code", "Claude Code"},
      {"claude-ai", "Claude"},
      {"claude", "Claude"},
      {"codex-mcp-client", "Codex"},
      {"cursor-vscode", "Cursor"},
  };
  for (const auto& [id, label] : kKnown) {
    if (lower == id) {
      return std::string(label);
    }
  }
  return clean;
}

std::string MakeRef(int document, int node) {
  return base::StrCat(
      {"d", base::NumberToString(document), "e", base::NumberToString(node)});
}

std::optional<Ref> ParseRef(std::string_view text) {
  const size_t e = text.find('e');
  if (!text.starts_with('d') || e == std::string_view::npos) {
    return std::nullopt;
  }
  Ref ref;
  if (!base::StringToInt(text.substr(1, e - 1), &ref.document) ||
      !base::StringToInt(text.substr(e + 1), &ref.node) || ref.document <= 0 ||
      ref.node <= 0) {
    return std::nullopt;
  }
  return ref;
}

void AddFrameNodes(base::ListValue& nodes,
                   base::ListValue frame_nodes,
                   int owner,
                   int index) {
  const std::string prefix =
      base::StrCat({"f", base::NumberToString(index), ":"});
  std::string root;
  for (base::Value& value : frame_nodes) {
    base::DictValue* node = value.GetIfDict();
    if (!node) {
      continue;
    }
    const std::string id = prefix + StringOf(*node, "nodeId");
    if (root.empty()) {
      root = id;
    }
    node->Set("nodeId", id);
    if (base::ListValue* children = node->FindList("childIds")) {
      for (base::Value& child : *children) {
        if (child.is_string()) {
          child = base::Value(prefix + child.GetString());
        }
      }
    }
  }
  if (root.empty()) {
    return;
  }
  for (base::Value& value : nodes) {
    base::DictValue* node = value.GetIfDict();
    if (node && node->FindInt("backendDOMNodeId").value_or(0) == owner) {
      node->EnsureList("childIds")->Append(root);
      break;
    }
  }
  for (base::Value& value : frame_nodes) {
    nodes.Append(std::move(value));
  }
}

std::map<int, std::string> FieldNodes(const base::ListValue& nodes) {
  std::map<int, std::string> fields;
  for (const base::Value& value : nodes) {
    const base::DictValue* node = value.GetIfDict();
    if (!node) {
      continue;
    }
    const int id = node->FindInt("backendDOMNodeId").value_or(0);
    if (id > 0 && RoleOf(*node) != "StaticText" &&
        RoleOf(*node) != "InlineTextBox" &&
        (IsFieldRole(RoleOf(*node)) || !PropertyOf(*node, "editable").empty())) {
      fields[id] = NameOf(*node);
    }
  }
  return fields;
}

Outline MakeOutline(const base::ListValue& nodes,
                    const std::map<int, Secret>& secrets,
                    const OutlineOptions& options) {
  return OutlineWriter(nodes, secrets, options).Write();
}

std::optional<KeyPress> ParseKey(std::string_view combination) {
  KeyPress press;
  std::string_view rest = combination;
  // "Cmd++": the last + is the key.
  for (size_t plus = rest.find('+');
       plus != std::string_view::npos && plus > 0 && plus + 1 < rest.size();
       plus = rest.find('+')) {
    const std::string modifier = base::ToLowerASCII(rest.substr(0, plus));
    if (modifier == "shift") {
      press.modifiers |= kShift;
    } else if (modifier == "cmd" || modifier == "meta" ||
               modifier == "command") {
      press.modifiers |= kMeta;
    } else if (modifier == "ctrl" || modifier == "control") {
      press.modifiers |= kCtrl;
    } else if (modifier == "alt" || modifier == "option") {
      press.modifiers |= kAlt;
    } else {
      return std::nullopt;
    }
    rest.remove_prefix(plus + 1);
  }
  const bool shortcut = press.modifiers & (kCtrl | kMeta);

  const std::string lower = base::ToLowerASCII(rest);
  const auto named =
      std::ranges::find(kNamedKeys, std::string_view(lower), &NamedKey::name);
  if (named != std::ranges::end(kNamedKeys)) {
    press.key = named->key;
    press.code = named->code;
    press.windows_key_code = named->windows_key_code;
    press.text = shortcut ? "" : named->text;
    press.edits = named->edits;
  } else {
    // One character.
    if (!base::IsStringUTF8(rest) || rest.empty()) {
      return std::nullopt;
    }
    size_t index = 0;
    base_icu::UChar32 character = 0;
    if (!base::ReadUnicodeCharacter(rest, &index, &character) ||
        index + 1 != rest.size() || character < 0x20) {
      return std::nullopt;
    }
    press.key = std::string(rest);
    if (rest.size() == 1 && base::IsAsciiAlpha(rest[0])) {
      const char letter = (press.modifiers & kShift) ? base::ToUpperASCII(rest[0])
                          : shortcut ? base::ToLowerASCII(rest[0])
                                     : rest[0];
      // What the user copied is theirs, and so is what will be.
      if (shortcut && std::string_view("cxv").contains(
                          base::ToLowerASCII(rest[0]))) {
        return std::nullopt;
      }
      press.key = std::string(1, letter);
      press.code = base::StrCat({"Key", std::string(1, base::ToUpperASCII(
                                                           rest[0]))});
      press.windows_key_code = base::ToUpperASCII(rest[0]);
    } else if (rest.size() == 1 && base::IsAsciiDigit(rest[0])) {
      press.code = base::StrCat({"Digit", rest});
      press.windows_key_code = rest[0];
    }
    press.text = shortcut ? "" : press.key;
    press.edits = true;
  }
  for (const EditCommand& edit : kEditCommands) {
    if (edit.modifiers == press.modifiers && edit.key == press.key) {
      press.command = edit.command;
    }
  }
  return press;
}

base::DictValue KeyEvent(const KeyPress& press, bool down) {
  base::DictValue event;
  event.Set("type", !down              ? "keyUp"
                    : press.text.empty() ? "rawKeyDown"
                                         : "keyDown");
  event.Set("key", press.key);
  if (!press.code.empty()) {
    event.Set("code", press.code);
  }
  event.Set("modifiers", press.modifiers);
  if (press.windows_key_code) {
    event.Set("windowsVirtualKeyCode", press.windows_key_code);
  }
  if (down && !press.text.empty()) {
    event.Set("text", press.text);
    event.Set("unmodifiedText", press.text);
  }
  if (down && !press.command.empty()) {
    event.Set("commands", base::ListValue().Append(press.command));
  }
  return event;
}

}  // namespace bro::mcp
