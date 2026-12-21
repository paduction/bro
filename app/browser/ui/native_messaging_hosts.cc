#include "bro/browser/ui/native_messaging_hosts.h"

#include <set>
#include <string>

#include "base/base_paths.h"
#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/path_service.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/common/chrome_paths.h"

namespace bro {

namespace {

// The browsers' folders, in ~/Library/Application Support, the first one
// having a manifest giving it.
constexpr const char* kBrowserFolders[] = {
    "Google/Chrome/NativeMessagingHosts",
    "Arc/User Data/NativeMessagingHosts",
    "Microsoft Edge/NativeMessagingHosts",
    "BraveSoftware/Brave-Browser/NativeMessagingHosts",
    "Vivaldi/NativeMessagingHosts",
    "Chromium/NativeMessagingHosts",
};

// 1Password's, as it writes it for Chrome: its helper, for its extensions
// (the Chrome Web Store's, Edge's, its betas).
constexpr char k1PasswordName[] = "com.1password.1password.json";
constexpr char k1PasswordHelper[] =
    "/Applications/1Password.app/Contents/Library/LoginItems/"
    "1Password Browser Helper.app/Contents/MacOS/1Password-BrowserSupport";
constexpr const char* k1PasswordExtensions[] = {
    "hjlinigoblmkhjejkmbegnoaljkphmgo", "bkpbhnjcbehoklfkljkkbbmipaphipgl",
    "gejiddohjgogedgjnonbofjigllpkmbf", "khgocmkkpikpnmmkgmdnfckapcdkgfaf",
    "aeblfdkhhhdcdjpifhhbdiojplfjncoa", "dppgmdbiimibapkepcbdbmkaabgiofem",
};

// `link` is free for a new one: none there, or a link whose target is gone
// (an app removed). A file of its own (written by an app, by the user, by
// Bro for 1Password) is left as it is.
bool Free(const base::FilePath& link) {
  base::FilePath target;
  if (base::ReadSymbolicLink(link, &target)) {
    if (base::PathExists(target)) {
      return false;
    }
    base::DeleteFile(link);
    return true;
  }
  return !base::PathExists(link);
}

void Write1PasswordManifest(const base::FilePath& folder) {
  const base::FilePath path = folder.AppendASCII(k1PasswordName);
  if (!base::PathExists(base::FilePath(k1PasswordHelper)) || !Free(path)) {
    return;
  }
  base::ListValue origins;
  for (const char* id : k1PasswordExtensions) {
    origins.Append(std::string("chrome-extension://") + id + "/");
  }
  const std::optional<std::string> json =
      base::WriteJsonWithOptions(base::DictValue()
                                     .Set("name", "com.1password.1password")
                                     .Set("description", "1Password BrowserSupport")
                                     .Set("path", k1PasswordHelper)
                                     .Set("type", "stdio")
                                     .Set("allowed_origins", std::move(origins)),
                                 base::JSONWriter::OPTIONS_PRETTY_PRINT);
  if (json) {
    base::WriteFile(path, *json);
  }
}

void LinkHosts(const base::FilePath& folder) {
  base::FilePath support;
  if (!base::PathService::Get(base::DIR_APP_DATA, &support) ||
      !base::CreateDirectory(folder)) {
    return;
  }
  std::set<base::FilePath::StringType> seen;
  for (const char* browser : kBrowserFolders) {
    base::FileEnumerator manifests(support.AppendASCII(browser),
                                   /*recursive=*/false,
                                   base::FileEnumerator::FILES,
                                   FILE_PATH_LITERAL("*.json"));
    for (base::FilePath manifest = manifests.Next(); !manifest.empty();
         manifest = manifests.Next()) {
      const base::FilePath name = manifest.BaseName();
      if (!seen.insert(name.value()).second) {
        continue;
      }
      const base::FilePath link = folder.Append(name);
      if (Free(link)) {
        // A link, not a copy: the app's updates (a new helper, new
        // extension ids) come with it.
        base::CreateSymbolicLink(manifest, link);
      }
    }
  }
  Write1PasswordManifest(folder);
}

}  // namespace

void EnsureNativeMessagingHosts() {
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
      FROM_HERE,
      // Before the extensions look for their app (not after start-up).
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
      base::BindOnce(&LinkHosts, folder));
}

}  // namespace bro
