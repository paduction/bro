#include "bro/browser/ui/mcp_control.h"

#include <set>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/mcp_control_ui.h"
#include "bro/browser/ui/mcp_page_text.h"
#include "bro/browser/ui/mcp_tools.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/common/chrome_paths_internal.h"
#include "chrome/common/chrome_switches.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"

namespace bro::mcp {

namespace {

// Assistants give up on a tool after a minute, often.
constexpr base::TimeDelta kAnswerTime = base::Seconds(50);
// After a refusal or "Arrêter", nothing is asked again for a while.
constexpr base::TimeDelta kQuietTime = base::Seconds(60);
constexpr base::TimeDelta kUnusedTime = base::Minutes(15);
constexpr size_t kMaxWaiting = 20;

constexpr char kRefused[] =
    "The user refused to let you act in their pages, or just stopped you. "
    "Don't try again by yourself: ask them what they want.";

std::set<ControlSession*>& Sessions() {
  static base::NoDestructor<std::set<ControlSession*>> sessions;
  return *sessions;
}

// Until when a refusal holds, for every assistant: one can connect again.
base::TimeTicks& QuietUntil() {
  static base::TimeTicks until;
  return until;
}

// The card in front, if any: one at a time.
ControlSession*& Asking() {
  static ControlSession* asking = nullptr;
  return asking;
}

// The sign on the window an assistant acts in, while one may.
std::unique_ptr<ControlSign>& Sign() {
  static base::NoDestructor<std::unique_ptr<ControlSign>> sign;
  return *sign;
}

BrowserWindowInterface* LastWindow(Profile* profile) {
  BrowserWindowInterface* last = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        if (window->GetProfile() == profile &&
            window->GetType() == BrowserWindowInterface::TYPE_NORMAL) {
          last = window;
        }
        return !last;
      });
  return last;
}

// Development aid, for scripts/mcp-control-test.py: the answer in place of
// the user's ("grant", "refuse", or "stop": granted, then stopped). Only for
// a profile made for the test: --user-data-dir is given, and the profile
// isn't in Bro's usual directory.
std::string TestAnswer(Profile* profile) {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  const std::string answer =
      command_line->GetSwitchValueASCII("bro-mcp-consent-test");
  if (answer.empty() ||
      command_line->GetSwitchValuePath(switches::kUserDataDir).empty()) {
    return std::string();
  }
  base::FilePath usual;
  if (!chrome::GetDefaultUserDataDirectory(&usual) ||
      usual == profile->GetPath() || usual.IsParent(profile->GetPath())) {
    return std::string();
  }
  return answer;
}

// The properties of every control tool, before its own.
base::DictValue Properties() {
  return base::DictValue().Set(
      "tab_id", Property("integer", "The tab to act in (list_tabs)."));
}

base::DictValue RefProperty() {
  return Property("string", "The element's ref, from snapshot_page.");
}

}  // namespace

base::ListValue ControlTools() {
  base::ListValue tools;
  tools.Append(Tool(
      "snapshot_page", "Look at a page's elements",
      "The outline of the page in tab `tab_id`: its headings, texts, links, "
      "buttons and fields, each with a ref to use with click, fill_field… "
      "Start here. Passwords, one-time codes and payment cards are hidden. "
      "Frames from other sites aren't in it: take_screenshot shows them. The "
      "first of these tools asks the user to let you act in their pages, and "
      "waits for the answer.",
      Schema(Properties()
                 .Set("interactive_only",
                      Property("boolean",
                               "Only what can be acted on, and headings."))
                 .Set("max_chars",
                      Property("integer", "At most this many characters "
                                          "(default 20000, up to 100000).")),
             {"tab_id"}),
      /*read_only=*/true));
  tools.Append(Tool(
      "take_screenshot", "Take a picture of a page",
      "A JPEG picture of the part of the page in view, at most 1280 pixels "
      "wide. click and hover take x and y in its pixels.",
      Schema(Properties(), {"tab_id"}), /*read_only=*/true));
  tools.Append(Tool(
      "click", "Click",
      "Clicks an element (ref), or a point of the last take_screenshot (x, "
      "y). Ask the user before what can't be undone or binds them: buying, "
      "sending, publishing, deleting, accepting terms.",
      Schema(Properties()
                 .Set("ref", RefProperty())
                 .Set("x", Property("number", "In the last picture's pixels."))
                 .Set("y", Property("number", "In the last picture's pixels."))
                 .Set("double", Property("boolean", "A double click.")),
             {"tab_id"}),
      /*read_only=*/false, /*destructive=*/true));
  tools.Append(Tool(
      "hover", "Point at an element",
      "Moves the pointer onto an element (ref) or a point of the last "
      "take_screenshot (x, y), to open a menu or a tooltip.",
      Schema(Properties()
                 .Set("ref", RefProperty())
                 .Set("x", Property("number", "In the last picture's pixels."))
                 .Set("y", Property("number", "In the last picture's pixels.")),
             {"tab_id"}),
      /*read_only=*/false));
  tools.Append(Tool(
      "fill_field", "Fill a field",
      "Replaces what a field holds with `text`; an empty text empties it. "
      "Dates, times, colors and ranges too (2026-12-31, 18:30, #1a2b3c, 42). "
      "Never passwords, one-time codes or payment cards: the user fills "
      "them.",
      Schema(Properties()
                 .Set("ref", RefProperty())
                 .Set("text", Property("string", "What the field will hold.")),
             {"tab_id", "ref", "text"}),
      /*read_only=*/false));
  tools.Append(Tool(
      "type_text", "Type text",
      "Types `text` on the keyboard, after what the field holds: in the "
      "element `ref`, else where the focus is. For pages that react to each "
      "key; fill_field is simpler for forms.",
      Schema(Properties()
                 .Set("ref", RefProperty())
                 .Set("text", Property("string", "The text to type."))
                 .Set("submit", Property("boolean", "Then press Enter.")),
             {"tab_id", "text"}),
      /*read_only=*/false, /*destructive=*/true));
  tools.Append(Tool(
      "select_option", "Choose in a list",
      "Chooses in a drop-down list (a plain one: for the others, click the "
      "list, then the option).",
      Schema(Properties()
                 .Set("ref", RefProperty())
                 .Set("values",
                      base::DictValue()
                          .Set("type", "array")
                          .Set("items", base::DictValue().Set("type", "string"))
                          .Set("description",
                               "The text of the option, or of each one when "
                               "the list takes several.")),
             {"tab_id", "ref", "values"}),
      /*read_only=*/false));
  tools.Append(Tool(
      "press_key", "Press a key",
      "Presses a key where the focus is, alone or with others: Enter, Tab, "
      "Escape, Space, Backspace, Delete, ArrowDown, Home, PageDown, a, "
      "Shift+Tab, Cmd+A. Not the copy, cut and paste shortcuts.",
      Schema(Properties()
                 .Set("key", Property("string", "The key."))
                 .Set("times",
                      Property("integer", "How many times (default 1, up to "
                                          "50).")),
             {"tab_id", "key"}),
      /*read_only=*/false, /*destructive=*/true));
  tools.Append(Tool(
      "scroll_page", "Scroll",
      "Scrolls the page, or what scrolls around the element `ref`; with a "
      "ref and no direction, brings the element into view.",
      Schema(Properties()
                 .Set("direction",
                      Property("string", "up, down, left or right."))
                 .Set("screens",
                      Property("number", "How far, in screens (default 1)."))
                 .Set("pixels", Property("number", "How far, in pixels."))
                 .Set("ref", RefProperty()),
             {"tab_id"}),
      /*read_only=*/false));
  tools.Append(Tool(
      "navigate", "Go to an address",
      "Opens an http or https address in the tab, and waits for the page. "
      "open_url opens it in a new tab.",
      Schema(Properties().Set("url", Property("string", "The address.")),
             {"tab_id", "url"}),
      /*read_only=*/false));
  tools.Append(Tool("go_back", "Go back", "The tab's previous page.",
                    Schema(Properties(), {"tab_id"}), /*read_only=*/false));
  tools.Append(Tool("go_forward", "Go forward", "The tab's next page.",
                    Schema(Properties(), {"tab_id"}), /*read_only=*/false));
  tools.Append(Tool("reload_page", "Reload", "Loads the tab's page again.",
                    Schema(Properties(), {"tab_id"}), /*read_only=*/false));
  tools.Append(Tool(
      "wait_for", "Wait",
      "Waits for a text to show in the page (text) or to go (text_gone), for "
      "the address to contain something (url), or else for the page to be "
      "loaded.",
      Schema(Properties()
                 .Set("text", Property("string", "A text to wait for."))
                 .Set("text_gone",
                      Property("string", "A text to see go away."))
                 .Set("url", Property("string", "A part of the address."))
                 .Set("timeout_seconds",
                      Property("number", "At most (default 10, up to 60).")),
             {"tab_id"}),
      /*read_only=*/true));
  tools.Append(Tool(
      "read_console", "Read the console",
      "The page's console messages since the first tool used in this tab, at "
      "most 200.",
      Schema(Properties()
                 .Set("errors_only", Property("boolean", "Only the errors."))
                 .Set("max_results",
                      Property("integer", "Default 50, up to 200.")),
             {"tab_id"}),
      /*read_only=*/true));
  tools.Append(Tool(
      "read_network", "Read the requests",
      "The page's finished requests since the first tool used in this tab, at "
      "most 200: method, status, address, kind. Never their headers, cookies "
      "or contents.",
      Schema(Properties()
                 .Set("failed_only", Property("boolean", "Only the failed."))
                 .Set("url_contains",
                      Property("string", "Only addresses with this in them."))
                 .Set("max_results",
                      Property("integer", "Default 50, up to 200.")),
             {"tab_id"}),
      /*read_only=*/true));
  return tools;
}

ControlSession::Pending::Pending(std::string name,
                                 base::DictValue arguments,
                                 Done done)
    : name(std::move(name)),
      arguments(std::move(arguments)),
      done(std::move(done)) {}
ControlSession::Pending::Pending(Pending&&) = default;
ControlSession::Pending& ControlSession::Pending::operator=(Pending&&) =
    default;
ControlSession::Pending::~Pending() = default;

ControlSession::ControlSession(Profile* profile)
    : profile_(profile), client_(Tr(u"Un assistant IA")) {
  Sessions().insert(this);
}

ControlSession::~ControlSession() {
  Revoke("Stopped.");
  Sessions().erase(this);
}

void ControlSession::set_client(std::string_view name) {
  const std::string label = ClientLabel(name);
  if (!label.empty()) {
    client_ = base::UTF8ToUTF16(label);
  }
}

void ControlSession::Call(const std::string& name,
                          const base::DictValue& arguments,
                          Done done) {
  if (waiting_.size() >= kMaxWaiting) {
    std::move(done).Run(TextContent("Too many calls at once."), true);
    return;
  }
  waiting_.emplace_back(name, arguments.Clone(), std::move(done));
  Next();
}

void ControlSession::Next() {
  if (running_ || waiting_.empty() || state_ == State::kAsking) {
    return;
  }
  if (state_ == State::kNone) {
    Ask();
    return;
  }
  Pending call = std::move(waiting_.front());
  waiting_.pop_front();
  RunTool(std::move(call));
}

void ControlSession::Ask() {
  if (base::TimeTicks::Now() < QuietUntil()) {
    AnswerAll(kRefused);
    return;
  }
  const std::string test = TestAnswer(profile_);
  if (test == "refuse") {
    OnAnswer(false);
    return;
  }
  if (test == "grant" || test == "stop") {
    Grant();
    if (test == "stop") {
      base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, base::BindOnce(&ControlSession::StopAll),
          base::Seconds(3));
    }
    return;
  }
  BrowserWindowInterface* window = LastWindow(profile_);
  if (Asking() || !window) {
    AnswerAll(window ? "Bro is asking the user about another assistant: try "
                       "again in a minute."
                     : "Bro has no window open to ask the user in.");
    return;
  }
  card_ = ConsentCard::Show(window, client_,
                            base::BindOnce(&ControlSession::OnAnswer,
                                           weak_factory_.GetWeakPtr()));
  if (!card_) {
    AnswerAll("Bro has no window open to ask the user in.");
    return;
  }
  state_ = State::kAsking;
  Asking() = this;
  answer_timer_.Start(FROM_HERE, kAnswerTime,
                      base::BindOnce(&ControlSession::OnNoAnswer,
                                     base::Unretained(this)));
}

void ControlSession::OnAnswer(bool allowed) {
  if (allowed) {
    Grant();
    return;
  }
  QuietUntil() = base::TimeTicks::Now() + kQuietTime;
  Revoke(kRefused);
}

void ControlSession::OnNoAnswer() {
  Revoke(
      "The user hasn't answered Bro's question yet (may you act in their "
      "pages?). Tell them Bro asks it in its window, then try again.");
}

void ControlSession::Grant() {
  answer_timer_.Stop();
  card_.reset();
  if (Asking() == this) {
    Asking() = nullptr;
  }
  state_ = State::kGranted;
  unused_timer_.Start(
      FROM_HERE, kUnusedTime,
      base::BindOnce(&ControlSession::Revoke, base::Unretained(this),
                     "Unused for a while: ask again."));
  if (BrowserWindowInterface* window = LastWindow(profile_)) {
    Sign() = ControlSign::Show(window, client_,
                               base::BindRepeating(&ControlSession::StopAll));
  }
  Next();
}

void ControlSession::RunTool(Pending call) {
  unused_timer_.Reset();
  tabs::TabInterface* tab = TabOf(profile_, call.arguments.Find("tab_id"));
  if (!tab) {
    OnDone(std::move(call.done),
           TextContent("tab_id is needed: a tab of list_tabs (never a private "
                       "one)."),
           true);
    return;
  }
  content::WebContents* contents = tab->GetContents();
  if (contents->WasDiscarded()) {
    contents->GetController().LoadIfNecessary();
    OnDone(std::move(call.done),
           TextContent("This tab was asleep: Bro is loading it. Call wait_for, "
                       "then this tool again."),
           true);
    return;
  }
  // Where the assistant acts, the sign goes.
  BrowserWindowInterface* window = tab->GetBrowserWindowInterface();
  if (window && (!Sign() || !Sign()->IsOn(window))) {
    Sign() = ControlSign::Show(window, client_,
                               base::BindRepeating(&ControlSession::StopAll));
  }
  if (!window || !Sign()) {
    OnDone(std::move(call.done),
           TextContent("This tab has no window: show_tab first."), true);
    return;
  }
  std::unique_ptr<PageDriver>& driver =
      drivers_[tab->GetHandle().raw_value()];
  if (!driver || driver->web_contents() != contents) {
    driver = std::make_unique<PageDriver>(contents);
  }
  running_ = true;
  driver->Run(call.name, call.arguments,
              base::BindOnce(&ControlSession::OnDone,
                             weak_factory_.GetWeakPtr(), std::move(call.done)));
}

void ControlSession::OnDone(Done done, base::ListValue content, bool error) {
  running_ = false;
  if (unused_timer_.IsRunning()) {
    unused_timer_.Reset();
  }
  // Tabs closed since.
  std::erase_if(drivers_,
                [](const auto& each) { return !each.second->web_contents(); });
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&ControlSession::Next, weak_factory_.GetWeakPtr()));
  std::move(done).Run(std::move(content), error);
}

void ControlSession::AnswerAll(const std::string& why) {
  std::deque<Pending> waiting = std::exchange(waiting_, {});
  for (Pending& call : waiting) {
    std::move(call.done).Run(TextContent(why), true);
  }
}

void ControlSession::Revoke(const std::string& why) {
  answer_timer_.Stop();
  unused_timer_.Stop();
  card_.reset();
  if (Asking() == this) {
    Asking() = nullptr;
  }
  state_ = State::kNone;
  // At once: no key or click after this.
  for (auto& [tab, driver] : drivers_) {
    driver->Cancel(why);
  }
  drivers_.clear();
  bool acting = false;
  for (const ControlSession* session : Sessions()) {
    acting = acting || session->state_ == State::kGranted;
  }
  if (!acting) {
    Sign().reset();
  }
  AnswerAll(why);
}

// static
void ControlSession::StopAll() {
  QuietUntil() = base::TimeTicks::Now() + kQuietTime;
  // A session may go as its tools answer.
  const std::set<ControlSession*> sessions = Sessions();
  for (ControlSession* session : sessions) {
    if (Sessions().contains(session) && session->state_ != State::kNone) {
      session->Revoke(kRefused);
    }
  }
}

}  // namespace bro::mcp
