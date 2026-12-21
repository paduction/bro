#ifndef BRO_BROWSER_UI_SPARKLE_UPDATER_H_
#define BRO_BROWSER_UI_SPARKLE_UPDATER_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "url/gurl.h"

namespace bro {

// Sparkle (https://sparkle-project.org), which downloads and installs a new
// Bro: the release DMG carries Sparkle.framework in Bro.app/Contents/
// Frameworks (scripts/package-dmg.sh), loaded at run time; a development
// build has none, and UpdateChecker only says that a version exists.
//
// Sparkle shows no window of its own: Bro's update card (update_notice.h)
// says when the new version is ready. It downloads in the background, checks
// the download's EdDSA signature (SUPublicEDKey in the Info.plist) and Apple
// signature, installs on quit, or now and relaunches (InstallNow).
class SparkleUpdater {
 public:
  struct Callbacks {
    // The new version is downloaded and installs on quit: its version
    // string ("2026.11.3.1530"), shown version, description and size.
    base::RepeatingCallback<void(const std::string& version,
                                 const std::string& label,
                                 const std::string& description,
                                 int64_t size)>
        ready;
    // Sparkle gave up (download, signature…): Bro falls back to the
    // release page.
    base::RepeatingClosure failed;
  };

  // Loads Sparkle (off the UI thread) and starts it on `feed`; `done` gets
  // null without Sparkle.
  static void Create(const GURL& feed,
                     Callbacks callbacks,
                     base::OnceCallback<void(std::unique_ptr<SparkleUpdater>)>
                         done);

  SparkleUpdater(const SparkleUpdater&) = delete;
  SparkleUpdater& operator=(const SparkleUpdater&) = delete;
  ~SparkleUpdater();

  // Sparkle's own checks (every 24 h) and its background downloads.
  void SetAutomatic(bool automatic);
  // Checks now, and downloads what it finds.
  void CheckInBackground();
  // Whether a downloaded version waits (InstallNow can run).
  bool ready() const;
  // Installs the downloaded version now: Bro quits and relaunches, its
  // windows restored.
  void InstallNow();

  // Called by the Objective-C side.
  struct State;
  State* state() { return state_.get(); }
  const Callbacks& callbacks() const { return callbacks_; }

 private:
  SparkleUpdater(Callbacks callbacks, std::unique_ptr<State> state);

  Callbacks callbacks_;
  std::unique_ptr<State> state_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_SPARKLE_UPDATER_H_
