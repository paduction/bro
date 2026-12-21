#ifndef BRO_BROWSER_UI_MCP_CONTROL_H_
#define BRO_BROWSER_UI_MCP_CONTROL_H_

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "bro/browser/ui/mcp_page.h"

class Profile;

// Who may act in the pages (mcp_page.h): an AI assistant connected to Bro
// (mcp_server.h) asks at its first such tool, the user answers in Bro's own
// window, and the leave lasts as long as the connection, or until it is left
// unused, taken back ("Arrêter" on the sign that says an assistant acts) or
// turned off in the settings. No tool gives it.
namespace bro::mcp {

class ConsentCard;

// tools/list's part for acting in pages.
base::ListValue ControlTools();

class ControlSession {
 public:
  // MCP content, and whether the tool failed.
  using Done = PageDriver::Done;

  explicit ControlSession(Profile* profile);
  ControlSession(const ControlSession&) = delete;
  ControlSession& operator=(const ControlSession&) = delete;
  ~ControlSession();

  // The name the assistant gave itself.
  void set_client(std::string_view name);

  // Runs control tool `name` once the calls before it are done and the user
  // agrees. `done` doesn't run after this session's end.
  void Call(const std::string& name,
            const base::DictValue& arguments,
            Done done);

  // Takes the leave back: the running and waiting tools answer `why`.
  void Revoke(const std::string& why);

  // Every session's ("Arrêter").
  static void StopAll();

 private:
  enum class State { kNone, kAsking, kGranted };
  struct Pending {
    Pending(std::string name, base::DictValue arguments, Done done);
    Pending(Pending&&);
    Pending& operator=(Pending&&);
    ~Pending();

    std::string name;
    base::DictValue arguments;
    Done done;
  };

  void Next();
  void Ask();
  void OnAnswer(bool allowed);
  void OnNoAnswer();
  void Grant();
  void RunTool(Pending call);
  void OnDone(Done done, base::ListValue content, bool error);
  // Answers every waiting tool with `why`.
  void AnswerAll(const std::string& why);

  const raw_ptr<Profile> profile_;
  std::u16string client_;
  State state_ = State::kNone;
  std::deque<Pending> waiting_;
  bool running_ = false;
  std::unique_ptr<ConsentCard> card_;
  base::OneShotTimer answer_timer_;
  // The leave ends when unused.
  base::OneShotTimer unused_timer_;
  // By tab (tabs::TabHandle's raw value).
  std::map<int, std::unique_ptr<PageDriver>> drivers_;
  base::WeakPtrFactory<ControlSession> weak_factory_{this};
};

}  // namespace bro::mcp

#endif  // BRO_BROWSER_UI_MCP_CONTROL_H_
