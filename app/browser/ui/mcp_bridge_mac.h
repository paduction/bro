#ifndef BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_
#define BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_

// Bro for AI assistants (mcp_server.h): `Bro --bro-mcp[=<profile dir>]`, the
// command an assistant (Claude Desktop, Claude Code…) runs, relays its
// standard input and output to the socket of the running Bro, which it
// opens when needed. Plain POSIX: it runs from the executable's main(),
// before anything of Chromium.

#ifdef UNSAFE_BUFFERS_BUILD
// Plain C on argv, sockaddr and read buffers, before Chromium's base.
#pragma allow_unsafe_buffers
#pragma allow_unsafe_libc_calls
#endif

#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <string>

extern char** environ;

namespace bro {

inline bool IsMcpBridgeCommand(int argc, char* argv[]) {
  return argc > 1 && strncmp(argv[1], "--bro-mcp", 9) == 0 &&
         (argv[1][9] == '\0' || argv[1][9] == '=');
}

inline int ConnectToMcpSocket(const std::string& path) {
  sockaddr_un address = {};
  address.sun_family = AF_UNIX;
  if (path.size() >= sizeof(address.sun_path)) {
    return -1;
  }
  path.copy(address.sun_path, path.size());
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) !=
      0) {
    close(fd);
    return -1;
  }
  return fd;
}

// Writes all of `size` bytes; false when the other side is gone.
inline bool WriteAll(int fd, const char* data, size_t size) {
  while (size > 0) {
    const ssize_t written = write(fd, data, size);
    if (written < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    data += written;
    size -= static_cast<size_t>(written);
  }
  return true;
}

// `exec_path`: this executable (…/Bro.app/Contents/MacOS/Bro).
inline int RunMcpBridge(int argc, char* argv[], const char* exec_path) {
  std::string dir;
  const bool own_dir = argv[1][9] == '=';
  if (own_dir) {
    dir = argv[1] + 10;
  } else {
    const char* home = getenv("HOME");
    dir = std::string(home ? home : "") + "/Library/Application Support/Bro";
  }
  const std::string socket_path = dir + "/mcp.sock";

  int fd = ConnectToMcpSocket(socket_path);
  if (fd < 0) {
    // Bro is not running: open it, in the background, and wait for it. On
    // another profile directory than its usual one, a Bro of its own on it
    // (-n: even beside the usual Bro, same bundle id).
    std::string bundle = exec_path;
    const size_t contents = bundle.rfind("/Contents/MacOS/");
    if (contents != std::string::npos) {
      bundle.resize(contents);
      const std::string profile = "--user-data-dir=" + dir;
      const char* usual_argv[] = {"/usr/bin/open", "-g", "-a", bundle.c_str(),
                                  nullptr};
      const char* own_argv[] = {"/usr/bin/open", "-n",    "-g",
                                "-a",            bundle.c_str(), "--args",
                                profile.c_str(), nullptr};
      pid_t pid;
      posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr,
                  const_cast<char* const*>(own_dir ? own_argv : usual_argv),
                  environ);
    }
    // A cold start can take a while.
    for (int i = 0; i < 90 && fd < 0; ++i) {
      usleep(500 * 1000);
      fd = ConnectToMcpSocket(socket_path);
    }
  }
  if (fd < 0) {
    fprintf(stderr,
            "Bro: open Bro and turn on Réglages de Bro › Intelligence › "
            "« Laisser les assistants IA utiliser Bro ».\n");
    return 1;
  }

  // Both ways until either side closes.
  pollfd fds[2] = {{STDIN_FILENO, POLLIN, 0}, {fd, POLLIN, 0}};
  char buffer[65536];
  while (true) {
    if (poll(fds, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    bool done = false;
    for (int i = 0; i < 2 && !done; ++i) {
      if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
        continue;
      }
      const ssize_t got = read(fds[i].fd, buffer, sizeof(buffer));
      if (got < 0 && errno == EINTR) {
        continue;
      }
      done = got <= 0 ||
             !WriteAll(i == 0 ? fd : STDOUT_FILENO, buffer,
                       static_cast<size_t>(got));
    }
    if (done) {
      break;
    }
  }
  close(fd);
  return 0;
}

}  // namespace bro

#endif  // BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_
