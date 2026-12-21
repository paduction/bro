#ifndef BRO_BROWSER_UI_UPDATE_CHECKER_H_
#define BRO_BROWSER_UI_UPDATE_CHECKER_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "base/version.h"
#include "bro/browser/ui/about_update_hook.h"
#include "url/gurl.h"

namespace base {
template <typename T>
class NoDestructor;
}

namespace network {
class SimpleURLLoader;
}

namespace bro {

class SparkleUpdater;

// Detects that a newer Bro exists: reads Bro's update feed (a Sparkle
// appcast on browith.me, written by site/deploy.sh; the format the automatic
// install of phase 5 will use) 30 s after start, then every 24 h, and
// compares its highest version with this one's. It only reads the feed (a
// plain request, no identifier) and says so: the sidebar shows a notice, the
// command bar an action, both opening the download.
//
// The version is Bro's own, one per release ("2026.11.3.1530", the DMG's
// date and time), which scripts/package-dmg.sh writes in the app's
// Info.plist (BroVersion): a build without it (development) checks nothing.
// For tests: --bro-update-feed=URL and --bro-update-version=VERSION.
//
// With Sparkle in the app (the release DMG, sparkle_updater.h), a version
// found is downloaded in the background and installed on quit, or at once
// from the card ("Redémarrer maintenant"); the card comes once it is ready.
// Without it, or if it fails, the card leads to the download.
class UpdateChecker {
 public:
  struct Update {
    base::Version version;
    std::string label;  // "157.0" (shortVersionString), or the version.
    GURL page;          // The release page, or else the download.
    // The item's description as bullet points (its list items, or lines),
    // at most 4; the download's size in bytes (0 if unknown).
    std::vector<std::string> notes;
    int64_t size = 0;
    // Downloaded by Sparkle: installs on quit, or now (InstallNow).
    bool ready = false;
  };

  // The one checker of the browser, started by the first window.
  static UpdateChecker& Get();

  UpdateChecker(const UpdateChecker&) = delete;
  UpdateChecker& operator=(const UpdateChecker&) = delete;

  // Whether Bro has an update feed to read, and a version to compare.
  static bool IsConfigured();
  // This Bro's version (invalid for a development build), and the part of
  // it to show ("2026.11.3").
  static base::Version CurrentVersion();
  static std::string VersionLabel(const base::Version& version);
  // Starts the periodic check (once).
  void Start();
  // Whether the periodic check reads the feed (the user's choice, in
  // "Réglages de Bro"); checking by hand works either way.
  void SetAutomatic(bool automatic);
  bool automatic() const { return automatic_; }
  // Checks now ("Rechercher les mises à jour"); `done` gets whether a
  // newer version exists.
  void CheckNow(base::OnceCallback<void(bool)> done = {});
  // The same, asked for by hand: the windows say when nothing was found.
  void CheckByHand();
  base::CallbackListSubscription RegisterOnCheckedByHand(
      base::RepeatingCallback<void(bool)> cb);

  // When the feed was last read (null: never), and whether the last check
  // could not read it.
  base::Time last_checked() const { return last_checked_; }
  bool feed_failed() const { return feed_failed_; }
  // The newer version found, if any.
  const std::optional<Update>& update() const { return update_; }
  // Whether Bro installs updates itself (Sparkle, working).
  bool installs() const { return sparkle_ && !sparkle_failed_; }
  // Whether the card shows the update: ready, or to download by hand.
  bool ShouldNotify() const;
  // Installs the ready version: Bro quits and relaunches.
  void InstallNow();
  // "Plus tard": the notice goes until a still newer version.
  void Dismiss();
  bool dismissed() const;

  base::CallbackListSubscription RegisterOnChanged(base::RepeatingClosure cb);

  // The highest version of a parsed appcast (data_decoder's XML tree), its
  // notes in `language` ("fr", an item's description xml:lang) if there.
  static std::optional<Update> NewestInFeed(const base::Value& feed,
                                            std::string_view language);
  // An appcast item's description (HTML) as bullet points.
  static std::vector<std::string> NotesFromDescription(std::string html);

 private:
  friend class base::NoDestructor<UpdateChecker>;
  UpdateChecker();
  ~UpdateChecker();

  static GURL FeedUrl();
  // "À propos de Bro" (about_update_hook.h): checks, and says what it found.
  base::CallbackListSubscription ForAbout(AboutUpdateCallback callback);
  void ReportForAbout(const AboutUpdateCallback& callback) const;
  void OnFeed(base::OnceCallback<void(bool)> done,
              std::optional<std::string> body);
  void OnParsed(base::OnceCallback<void(bool)> done,
                std::optional<Update> update);
  void OnSparkle(std::unique_ptr<SparkleUpdater> sparkle);
  void OnSparkleReady(const std::string& version,
                      const std::string& label,
                      const std::string& description,
                      int64_t size);
  void OnSparkleFailed();

  bool started_ = false;
  bool automatic_ = true;
  base::RepeatingTimer timer_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  std::unique_ptr<SparkleUpdater> sparkle_;
  bool sparkle_failed_ = false;
  // The last check could not read the feed.
  bool feed_failed_ = false;
  base::Time last_checked_;
  std::optional<Update> update_;
  std::optional<base::Version> dismissed_version_;
  base::RepeatingClosureList on_changed_;
  base::RepeatingCallbackList<void(bool)> on_checked_by_hand_;
  base::WeakPtrFactory<UpdateChecker> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_UPDATE_CHECKER_H_
