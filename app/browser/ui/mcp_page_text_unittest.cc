#include "bro/browser/ui/mcp_page_text.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::mcp {
namespace {

base::ListValue List(std::string_view json) {
  std::optional<base::ListValue> list =
      base::JSONReader::ReadList(json, base::JSON_PARSE_RFC);
  EXPECT_TRUE(list) << json;
  return list ? std::move(*list) : base::ListValue();
}

FieldInfo Field(std::string type,
                std::string name,
                std::string label = std::string(),
                std::string autocomplete = std::string()) {
  FieldInfo field;
  field.tag = "INPUT";
  field.type = std::move(type);
  field.name = std::move(name);
  field.label = std::move(label);
  field.autocomplete = std::move(autocomplete);
  return field;
}

// A small page: a heading, a link in a paragraph, a named field, a password,
// a button.
constexpr char kPage[] = R"([
  {"nodeId": "1", "role": {"value": "RootWebArea"},
   "name": {"value": "Shop"}, "backendDOMNodeId": 1,
   "childIds": ["2", "3", "5", "6", "8"]},
  {"nodeId": "2", "role": {"value": "heading"}, "name": {"value": "Hello"},
   "properties": [{"name": "level", "value": {"value": 1}}],
   "backendDOMNodeId": 2, "childIds": ["20"]},
  {"nodeId": "20", "role": {"value": "StaticText"},
   "name": {"value": "Hello"}, "backendDOMNodeId": 20, "childIds": ["21"]},
  {"nodeId": "21", "role": {"value": "InlineTextBox"},
   "name": {"value": "Hello"}},
  {"nodeId": "3", "role": {"value": "paragraph"}, "backendDOMNodeId": 3,
   "childIds": ["30", "4"]},
  {"nodeId": "30", "role": {"value": "StaticText"},
   "name": {"value": "Read the "}, "backendDOMNodeId": 30},
  {"nodeId": "4", "role": {"value": "link"}, "name": {"value": "terms"},
   "properties": [{"name": "url",
                   "value": {"value": "https://a.test/terms?token=abc"}}],
   "backendDOMNodeId": 4},
  {"nodeId": "5", "role": {"value": "textbox"}, "name": {"value": "Name"},
   "value": {"value": "Ada"},
   "properties": [{"name": "editable", "value": {"value": "plaintext"}}],
   "backendDOMNodeId": 5, "childIds": ["50"]},
  {"nodeId": "50", "role": {"value": "StaticText"},
   "name": {"value": "Ada"}, "backendDOMNodeId": 50},
  {"nodeId": "6", "role": {"value": "generic"}, "ignored": true,
   "childIds": ["7"]},
  {"nodeId": "7", "role": {"value": "textbox"},
   "name": {"value": "Password"}, "value": {"value": "hunter2"},
   "properties": [{"name": "editable", "value": {"value": "plaintext"}}],
   "backendDOMNodeId": 7, "childIds": ["70"]},
  {"nodeId": "70", "role": {"value": "StaticText"},
   "name": {"value": "hunter2"}, "backendDOMNodeId": 70},
  {"nodeId": "8", "role": {"value": "button"}, "name": {"value": "Sign in"},
   "properties": [{"name": "disabled", "value": {"value": true}}],
   "backendDOMNodeId": 8}
])";

TEST(McpPageTextTest, FindsSecretFields) {
  EXPECT_EQ(SecretOf(Field("password", "x")), Secret::kPassword);
  EXPECT_EQ(SecretOf(Field("text", "user_pwd")), Secret::kPassword);
  EXPECT_EQ(SecretOf(Field("text", "x", "Mot de passe")), Secret::kPassword);
  EXPECT_EQ(SecretOf(Field("text", "x", "", "section-a current-password")),
            Secret::kPassword);
  EXPECT_EQ(SecretOf(Field("text", "x", "", "one-time-code")),
            Secret::kOneTimeCode);
  EXPECT_EQ(SecretOf(Field("tel", "otpDigit1")), Secret::kOneTimeCode);
  EXPECT_EQ(SecretOf(Field("text", "x", "Enter the 6-digit code")),
            Secret::kOneTimeCode);
  EXPECT_EQ(SecretOf(Field("tel", "x", "", "cc-number")),
            Secret::kPaymentCard);
  EXPECT_EQ(SecretOf(Field("text", "cardNumber")), Secret::kPaymentCard);
  EXPECT_EQ(SecretOf(Field("text", "card_cvc")), Secret::kPaymentCard);
  EXPECT_EQ(SecretOf(Field("select-one", "ccExpMonth")),
            Secret::kPaymentCard);
  EXPECT_EQ(SecretOf(Field("text", "x", "Numéro de carte")),
            Secret::kPaymentCard);
}

TEST(McpPageTextTest, LeavesOtherFieldsAlone) {
  EXPECT_EQ(SecretOf(Field("text", "firstName", "First name")), Secret::kNone);
  EXPECT_EQ(SecretOf(Field("email", "email", "Email")), Secret::kNone);
  EXPECT_EQ(SecretOf(Field("search", "q", "Search")), Secret::kNone);
  EXPECT_EQ(SecretOf(Field("text", "shipping", "Postal code")), Secret::kNone);
  EXPECT_EQ(SecretOf(Field("text", "company", "Company", "organization")),
            Secret::kNone);
  // "Show the password" is a box to tick.
  EXPECT_EQ(SecretOf(Field("checkbox", "showPassword")), Secret::kNone);
}

TEST(McpPageTextTest, FieldFromNodeReadsAttributes) {
  const base::ListValue nodes = List(R"([
    {"nodeName": "INPUT",
     "attributes": ["type", "text", "NAME", "a", "id", "b",
                    "placeholder", "CVC", "autocomplete", "off"]}])");
  const FieldInfo field = FieldFromNode(nodes[0].GetDict(), "Label");
  EXPECT_EQ(field.tag, "INPUT");
  EXPECT_EQ(field.type, "text");
  EXPECT_EQ(field.name, "a");
  EXPECT_EQ(field.id, "b");
  EXPECT_EQ(field.label, "Label CVC");
  EXPECT_EQ(SecretOf(field), Secret::kPaymentCard);
}

TEST(McpPageTextTest, KnowsCardNumbers) {
  // A payment provider's published test number.
  EXPECT_TRUE(LooksLikeCardNumber("4242 4242 4242 4242"));
  EXPECT_TRUE(LooksLikeCardNumber("4242-4242-4242-4242"));
  EXPECT_FALSE(LooksLikeCardNumber("4242 4242 4242 4241"));
  EXPECT_FALSE(LooksLikeCardNumber("4242"));
  EXPECT_FALSE(LooksLikeCardNumber("order 4242424242424242"));
  EXPECT_FALSE(LooksLikeCardNumber(""));
}

TEST(McpPageTextTest, RedactsUrls) {
  EXPECT_EQ(RedactUrl(GURL("https://u:p@a.test/x?page=2&token=abc#frag")),
            "https://a.test/x?page=2&token=…");
  EXPECT_EQ(RedactUrl(GURL("https://a.test/?apiKey=1&q=cat&sessionId=2")),
            "https://a.test/?apiKey=…&q=cat&sessionId=…");
  EXPECT_EQ(RedactUrl(GURL("https://a.test/?x=" + std::string(60, 'a'))),
            "https://a.test/?x=…");
  EXPECT_EQ(RedactUrl(GURL("https://a.test/?monkey=1&flag")),
            "https://a.test/?monkey=1&flag");
  EXPECT_EQ(RedactUrl(GURL("data:text/html,secret")), "data:…");
  EXPECT_EQ(RedactUrl(GURL()), "");
}

TEST(McpPageTextTest, NamesClients) {
  EXPECT_EQ(ClientLabel("claude-code"), "Claude Code");
  EXPECT_EQ(ClientLabel("claude-ai"), "Claude");
  EXPECT_EQ(ClientLabel("  my\n\ttool "), "my tool");
  EXPECT_EQ(ClientLabel(""), "");
  EXPECT_EQ(ClientLabel("\xFF\xFE"), "");
  EXPECT_LE(ClientLabel(std::string(200, 'a')).size(), 40u);
}

TEST(McpPageTextTest, ReadsRefs) {
  EXPECT_EQ(MakeRef(2, 41), "d2e41");
  const std::optional<Ref> ref = ParseRef("d2e41");
  ASSERT_TRUE(ref);
  EXPECT_EQ(ref->document, 2);
  EXPECT_EQ(ref->node, 41);
  for (const char* wrong : {"", "d2", "2e41", "d2e", "de4", "d2e41x", "d0e1",
                            "d1e-4", "e1d2", "[ref=d1e2]"}) {
    EXPECT_FALSE(ParseRef(wrong)) << wrong;
  }
}

TEST(McpPageTextTest, OutlinesAPage) {
  OutlineOptions options;
  options.document = 1;
  const Outline outline =
      MakeOutline(List(kPage), {{5, Secret::kNone}, {7, Secret::kPassword}},
                  options);
  EXPECT_EQ(outline.text,
            "- heading \"Hello\" [ref=d1e2] [level=1]\n"
            "- text \"Read the\"\n"
            "- link \"terms\" [ref=d1e4] → https://a.test/terms?token=…\n"
            "- textbox \"Name\" [ref=d1e5]: \"Ada\"\n"
            "- textbox \"Password\" [ref=d1e7] [password: hidden, only the "
            "user fills it]\n"
            "- button \"Sign in\" [ref=d1e8] [disabled]\n");
  EXPECT_FALSE(outline.cut);
  EXPECT_EQ(outline.nodes, (std::vector<int>{2, 4, 5, 7, 8}));
}

TEST(McpPageTextTest, OutlineNeverHoldsASecretValue) {
  // Even called after its content, as an unlabelled field is.
  const base::ListValue nodes = List(R"([
    {"nodeId": "1", "role": {"value": "textbox"},
     "name": {"value": "hunter2"}, "value": {"value": "hunter2"},
     "backendDOMNodeId": 3, "childIds": ["2"]},
    {"nodeId": "2", "role": {"value": "StaticText"},
     "name": {"value": "hunter2"}}])");
  const Outline outline =
      MakeOutline(nodes, {{3, Secret::kPassword}}, OutlineOptions());
  EXPECT_FALSE(outline.text.contains("hunter2")) << outline.text;
  // A card's number in a field that doesn't say so.
  const Outline card = MakeOutline(List(R"([
    {"nodeId": "1", "role": {"value": "textbox"}, "name": {"value": "N"},
     "value": {"value": "4242424242424242"}, "backendDOMNodeId": 3}])"),
                                   {{3, Secret::kNone}}, OutlineOptions());
  EXPECT_FALSE(card.text.contains("4242")) << card.text;
}

TEST(McpPageTextTest, OutlinesRichText) {
  const Outline outline = MakeOutline(List(R"([
    {"nodeId": "1", "role": {"value": "generic"}, "backendDOMNodeId": 3,
     "properties": [{"name": "editable", "value": {"value": "richtext"}}],
     "childIds": ["2"]},
    {"nodeId": "2", "role": {"value": "paragraph"}, "backendDOMNodeId": 4,
     "properties": [{"name": "editable", "value": {"value": "richtext"}}],
     "childIds": ["3"]},
    {"nodeId": "3", "role": {"value": "StaticText"},
     "name": {"value": "Dear Ada"}, "backendDOMNodeId": 5,
     "properties": [{"name": "editable", "value": {"value": "richtext"}}]}
    ])"),
                                      {}, OutlineOptions());
  EXPECT_EQ(outline.text,
            "- textbox [ref=d0e3]\n"
            "  - text \"Dear Ada\"\n");
}

TEST(McpPageTextTest, OutlineCanBeShorter) {
  OutlineOptions options;
  options.document = 1;
  options.interactive = true;
  const Outline outline = MakeOutline(List(kPage), {}, options);
  EXPECT_FALSE(outline.text.contains("Read the"));
  EXPECT_TRUE(outline.text.contains("link \"terms\""));
  options.max_chars = 60;
  const Outline cut = MakeOutline(List(kPage), {}, options);
  EXPECT_TRUE(cut.cut);
  EXPECT_LE(cut.text.size(), 60u);
}

TEST(McpPageTextTest, OutlineSurvivesLoops) {
  const Outline outline = MakeOutline(List(R"([
    {"nodeId": "1", "role": {"value": "main"}, "backendDOMNodeId": 1,
     "childIds": ["2", "nowhere"]},
    {"nodeId": "2", "role": {"value": "button"}, "name": {"value": "Go"},
     "backendDOMNodeId": 2, "childIds": ["1", "2"]}])"),
                                      {}, OutlineOptions());
  EXPECT_EQ(outline.nodes, (std::vector<int>{1, 2}));
  EXPECT_EQ(MakeOutline(base::ListValue(), {}, OutlineOptions()).text, "");
}

TEST(McpPageTextTest, PutsFramesInTheirPage) {
  base::ListValue nodes = List(R"([
    {"nodeId": "1", "role": {"value": "RootWebArea"}, "childIds": ["2"]},
    {"nodeId": "2", "role": {"value": "Iframe"}, "name": {"value": "Ad"},
     "backendDOMNodeId": 9}])");
  // The same ids as in the page.
  AddFrameNodes(nodes, List(R"([
    {"nodeId": "1", "role": {"value": "RootWebArea"}, "childIds": ["2"]},
    {"nodeId": "2", "role": {"value": "button"}, "name": {"value": "Buy"},
     "backendDOMNodeId": 12}])"),
                /*owner=*/9, /*index=*/1);
  OutlineOptions options;
  options.document = 3;
  EXPECT_EQ(MakeOutline(nodes, {}, options).text,
            "- Iframe \"Ad\" [ref=d3e9]\n"
            "  - button \"Buy\" [ref=d3e12]\n");
}

TEST(McpPageTextTest, FindsFieldsToCheck) {
  const std::map<int, std::string> fields = FieldNodes(List(kPage));
  EXPECT_EQ(fields, (std::map<int, std::string>{{5, "Name"},
                                                {7, "Password"}}));
}

TEST(McpPageTextTest, ParsesKeys) {
  std::optional<KeyPress> key = ParseKey("Enter");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->key, "Enter");
  EXPECT_EQ(key->text, "\r");
  EXPECT_EQ(key->windows_key_code, 13);
  EXPECT_FALSE(key->edits);

  key = ParseKey("shift+tab");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->key, "Tab");
  EXPECT_EQ(key->modifiers, 8);

  key = ParseKey("Cmd+A");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->key, "a");
  EXPECT_EQ(key->modifiers, 4);
  EXPECT_EQ(key->text, "");
  EXPECT_EQ(key->command, "SelectAll");

  key = ParseKey("é");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->text, "é");
  EXPECT_TRUE(key->edits);

  key = ParseKey("+");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->key, "+");

  key = ParseKey("Backspace");
  ASSERT_TRUE(key);
  EXPECT_EQ(key->command, "DeleteBackward");
  EXPECT_TRUE(key->edits);

  for (const char* wrong :
       {"", "Foo", "Hyper+A", "Cmd+C", "Ctrl+v", "cmd+x", "ab", "Cmd+"}) {
    EXPECT_FALSE(ParseKey(wrong)) << wrong;
  }
}

TEST(McpPageTextTest, MakesKeyEvents) {
  const KeyPress a = *ParseKey("a");
  const base::DictValue down = KeyEvent(a, true);
  EXPECT_EQ(*down.FindString("type"), "keyDown");
  EXPECT_EQ(*down.FindString("text"), "a");
  EXPECT_EQ(*down.FindString("code"), "KeyA");
  const base::DictValue up = KeyEvent(a, false);
  EXPECT_EQ(*up.FindString("type"), "keyUp");
  EXPECT_FALSE(up.FindString("text"));
  const base::DictValue all = KeyEvent(*ParseKey("Cmd+A"), true);
  EXPECT_EQ(*all.FindString("type"), "rawKeyDown");
  ASSERT_TRUE(all.FindList("commands"));
  EXPECT_EQ((*all.FindList("commands"))[0].GetString(), "SelectAll");
}

}  // namespace
}  // namespace bro::mcp
