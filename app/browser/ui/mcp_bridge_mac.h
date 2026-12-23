#ifndef BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_
#define BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_

// Bro for AI assistants (mcp_server.h): `Bro --bro-mcp[=<profile dir>]`, the
// command an assistant (Claude Desktop, Claude Code…) runs, relays its
// standard input and output to the socket of the running Bro, which it
// opens when needed. Plain C and POSIX: it runs from the executable's main()
// (chrome_exe_main_mac.c), before anything of Chromium. Without it there,
// the command starts a whole Bro, and the running one opens a new tab for
// it: scripts/package-dmg.sh checks that it is in.

#ifdef UNSAFE_BUFFERS_BUILD
// Plain C on argv, sockaddr and read buffers, before Chromium's base.
#pragma allow_unsafe_buffers
#pragma allow_unsafe_libc_calls
#endif

#include <errno.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <poll.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

extern char** environ;

static inline bool BroIsMcpBridgeCommand(int argc, char* argv[]) {
  return argc > 1 && strncmp(argv[1], "--bro-mcp", 9) == 0 &&
         (argv[1][9] == '\0' || argv[1][9] == '=');
}

static inline int BroConnectToMcpSocket(const char* path) {
  struct sockaddr_un address = {0};
  address.sun_family = AF_UNIX;
  if (strlcpy(address.sun_path, path, sizeof(address.sun_path)) >=
      sizeof(address.sun_path)) {
    return -1;
  }
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
  if (connect(fd, (struct sockaddr*)&address, sizeof(address)) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

// Writes all of `size` bytes; false when the other side is gone.
static inline bool BroWriteAll(int fd, const char* data, size_t size) {
  while (size > 0) {
    const ssize_t written = write(fd, data, size);
    if (written < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    data += written;
    size -= (size_t)written;
  }
  return true;
}

// Opens this Bro in the background. On another profile directory than its
// usual one (`own_dir`), a Bro of its own on it (-n: even beside the usual
// Bro, same bundle id).
static inline void BroOpenForMcp(const char* dir, bool own_dir) {
  char bundle[PATH_MAX];
  uint32_t size = sizeof(bundle);
  if (_NSGetExecutablePath(bundle, &size) != 0) {
    return;
  }
  // …/Bro.app/Contents/MacOS/Bro
  char* contents = strstr(bundle, "/Contents/MacOS/");
  if (!contents) {
    return;
  }
  *contents = '\0';
  char profile[PATH_MAX + 32];
  snprintf(profile, sizeof(profile), "--user-data-dir=%s", dir);
  char* usual_argv[] = {"/usr/bin/open", "-g", "-a", bundle, NULL};
  char* own_argv[] = {"/usr/bin/open", "-n",     "-g",    "-a",
                      bundle,          "--args", profile, NULL};
  pid_t pid;
  posix_spawn(&pid, "/usr/bin/open", NULL, NULL,
              own_dir ? own_argv : usual_argv, environ);
}

static inline int BroRunMcpBridge(char* argv[]) {
  char dir[PATH_MAX];
  const bool own_dir = argv[1][9] == '=';
  if (own_dir) {
    snprintf(dir, sizeof(dir), "%s", argv[1] + 10);
  } else {
    const char* home = getenv("HOME");
    snprintf(dir, sizeof(dir), "%s/Library/Application Support/Bro",
             home ? home : "");
  }
  char socket_path[PATH_MAX + 16];
  snprintf(socket_path, sizeof(socket_path), "%s/mcp.sock", dir);

  int fd = BroConnectToMcpSocket(socket_path);
  if (fd < 0) {
    // Bro is not running: open it, and wait for it (a cold start can take a
    // while).
    BroOpenForMcp(dir, own_dir);
    for (int i = 0; i < 90 && fd < 0; ++i) {
      usleep(500 * 1000);
      fd = BroConnectToMcpSocket(socket_path);
    }
  }
  if (fd < 0) {
    fprintf(stderr,
            "Bro: open Bro and turn on Réglages de Bro › Intelligence › "
            "« Laisser les assistants IA utiliser Bro ».\n");
    return 1;
  }

  // Both ways until either side closes.
  struct pollfd fds[2] = {{STDIN_FILENO, POLLIN, 0}, {fd, POLLIN, 0}};
  static char buffer[65536];
  bool done = false;
  while (!done) {
    if (poll(fds, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    for (int i = 0; i < 2 && !done; ++i) {
      if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
        continue;
      }
      const ssize_t got = read(fds[i].fd, buffer, sizeof(buffer));
      if (got < 0 && errno == EINTR) {
        continue;
      }
      done = got <= 0 ||
             !BroWriteAll(i == 0 ? fd : STDOUT_FILENO, buffer, (size_t)got);
    }
  }
  close(fd);
  return 0;
}

#endif  // BRO_BROWSER_UI_MCP_BRIDGE_MAC_H_
