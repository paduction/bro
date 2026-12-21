#ifndef BRO_BROWSER_UI_MCP_SERVER_H_
#define BRO_BROWSER_UI_MCP_SERVER_H_

#include <map>
#include <memory>
#include <string>

#include "base/files/file_descriptor_watcher_posix.h"
#include "base/files/file_path.h"
#include "base/files/scoped_file.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/prefs/pref_change_registrar.h"

class Profile;

// Bro for AI assistants (Claude Desktop, Claude Code…), as a Model Context
// Protocol server: off by default (Réglages de Bro › Intelligence), it
// lets them read the tabs, the pages and the history, and, when the user
// allows actions too, open, show, close and sort tabs. A third switch lets
// them act in the pages, each connection once the user agrees
// (mcp_control.h).
//
// The assistant starts Bro's own executable with --bro-mcp (mcp_bridge_mac.h),
// which relays its standard input and output to a Unix socket in Bro's
// profile directory, only the user's: newline-separated JSON-RPC messages,
// handled here on the UI thread.
namespace bro {

class McpServer : public ProfileObserver {
 public:
  static McpServer& Get();

  McpServer(const McpServer&) = delete;
  McpServer& operator=(const McpServer&) = delete;

  // The profile it serves (the first Bro window's); it listens while the
  // user allows it.
  void AttachProfile(Profile* profile);

  // The socket of the profiles in `user_data_dir` (mcp_bridge_mac.h).
  static base::FilePath SocketPath(const base::FilePath& user_data_dir);

 private:
  friend class base::NoDestructor<McpServer>;
  class Connection;

  McpServer();
  ~McpServer() override;

  void OnPrefsChanged();
  void Listen();
  void StopListening();
  void OnAcceptable();
  void OnConnectionClosed(Connection* connection);

  // A JSON-RPC request or notification of `connection`; `reply` sends the
  // response.
  void Handle(Connection* connection,
              base::DictValue message,
              base::OnceCallback<void(base::DictValue)> reply);

  // ProfileObserver:
  void OnProfileWillBeDestroyed(Profile* profile) override;

  raw_ptr<Profile> profile_ = nullptr;
  PrefChangeRegistrar prefs_;
  bool actions_ = false;
  bool control_ = false;
  base::FilePath socket_path_;
  base::ScopedFD listen_fd_;
  std::unique_ptr<base::FileDescriptorWatcher::Controller> accept_watch_;
  std::map<Connection*, std::unique_ptr<Connection>> connections_;
  base::WeakPtrFactory<McpServer> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_MCP_SERVER_H_
