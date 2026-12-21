#include "bro/browser/sync/icloud_passwords.h"

#include <atomic>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "chrome/common/chrome_paths.h"

namespace bro::sync {
namespace {

// Where macOS puts the manifest for Chrome (a link to its system volume).
constexpr char kAppleManifest[] =
    "/Library/Google/Chrome/NativeMessagingHosts/"
    "com.apple.passwordmanager.json";
constexpr char kManifestName[] = "com.apple.passwordmanager.json";

// Found by LinkManifest (the disk is not read on the UI thread).
std::atomic<bool> g_has_helper{false};

void LinkManifest(const base::FilePath& folder) {
  const base::FilePath target(kAppleManifest);
  const base::FilePath link = folder.Append(kManifestName);
  if (!base::PathExists(target)) {
    return;
  }
  g_has_helper = true;
  base::FilePath current;
  if (base::ReadSymbolicLink(link, &current) && current == target) {
    return;
  }
  if (!base::CreateDirectory(folder)) {
    return;
  }
  base::DeleteFile(link);
  // A link, not a copy: Apple's updates (new extension ids) come with it.
  base::CreateSymbolicLink(target, link);
}

}  // namespace

bool HasICloudPasswordsHelper() {
  return g_has_helper;
}

void EnsureICloudPasswordsHost() {
  static bool done = false;
  if (done) {
    return;
  }
  done = true;
  base::FilePath folder;
  if (!base::PathService::Get(chrome::DIR_USER_NATIVE_MESSAGING, &folder)) {
    return;
  }
  base::ThreadPool::PostTask(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&LinkManifest, folder));
}

}  // namespace bro::sync
