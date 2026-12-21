#include "bro/browser/ui/sparkle_updater.h"

#import <Foundation/Foundation.h>
#include <objc/runtime.h>

#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"

// Sparkle is loaded at run time: its classes are reached by name, and the
// part of its interface Bro uses is declared here (Sparkle 2's SPUUpdater.h,
// SUAppcastItem.h, SPUUserDriver.h, SPUUpdaterDelegate.h).
@protocol BroSPUUpdater <NSObject>
- (instancetype)initWithHostBundle:(NSBundle*)hostBundle
                 applicationBundle:(NSBundle*)applicationBundle
                        userDriver:(id)userDriver
                          delegate:(id)delegate;
- (BOOL)startUpdater:(NSError**)error;
- (void)checkForUpdatesInBackground;
@property(nonatomic) BOOL automaticallyChecksForUpdates;
@property(nonatomic) BOOL automaticallyDownloadsUpdates;
@property(nonatomic, readonly) BOOL sessionInProgress;
@end

@protocol BroSUAppcastItem <NSObject>
@property(nonatomic, copy, readonly) NSString* versionString;
@property(nonatomic, copy, readonly) NSString* displayVersionString;
@property(nonatomic, copy, readonly) NSString* itemDescription;
@property(nonatomic, readonly) uint64_t contentLength;
@end

@protocol BroSPUUserUpdateState <NSObject>
@property(nonatomic, readonly) NSInteger stage;
@end

namespace {

// SPUUserUpdateChoice and SPUUserUpdateStage.
constexpr NSInteger kChoiceInstall = 1;
constexpr NSInteger kStageNotDownloaded = 0;
// SUErrors.h: no newer version; authorization refused.
constexpr NSInteger kErrorNoUpdate = 1001;
constexpr NSInteger kErrorInstallationCanceled = 4007;

}  // namespace

// Sparkle's user driver (its windows: none, Bro's card instead) and its
// delegate.
@interface BroSparkleDriver : NSObject {
  raw_ptr<bro::SparkleUpdater> _owner;
}
@property(nonatomic, strong) id<BroSPUUpdater> updater;
// Bro's feed (or --bro-update-feed), not the Info.plist's.
@property(nonatomic, copy) NSString* feed;
// What installs the downloaded version now: Sparkle gives one or the other.
@property(nonatomic, copy) void (^immediateInstall)(void);
@property(nonatomic, copy) void (^installReply)(NSInteger);
- (instancetype)initWithOwner:(bro::SparkleUpdater*)owner;
@end

@implementation BroSparkleDriver

@synthesize updater = _updater;
@synthesize feed = _feed;
@synthesize immediateInstall = _immediateInstall;
@synthesize installReply = _installReply;

- (instancetype)initWithOwner:(bro::SparkleUpdater*)owner {
  if ((self = [super init])) {
    _owner = owner;
  }
  return self;
}

- (void)readyWithItem:(id<BroSUAppcastItem>)item {
  if (_owner && _owner->callbacks().ready) {
    _owner->callbacks().ready.Run(
        base::SysNSStringToUTF8(item.versionString ?: @""),
        base::SysNSStringToUTF8(item.displayVersionString ?: @""),
        base::SysNSStringToUTF8(item.itemDescription ?: @""),
        static_cast<int64_t>(item.contentLength));
  }
}

// SPUUpdaterDelegate.

- (NSString*)feedURLStringForUpdater:(id)updater {
  return self.feed;
}

- (BOOL)updaterShouldPromptForPermissionToCheckForUpdates:(id)updater {
  return NO;  // Bro's settings decide (UpdateChecker::SetAutomatic).
}

- (BOOL)updater:(id)updater
    willInstallUpdateOnQuit:(id<BroSUAppcastItem>)item
    immediateInstallationBlock:(void (^)(void))immediateInstallHandler {
  self.immediateInstall = immediateInstallHandler;
  [self readyWithItem:item];
  return YES;
}

- (void)updater:(id)updater didAbortWithError:(NSError*)error {
  if (error.code == kErrorNoUpdate ||
      error.code == kErrorInstallationCanceled) {
    return;
  }
  LOG(WARNING) << "Bro: Sparkle "
               << base::SysNSStringToUTF8(error.localizedDescription);
  if (_owner && _owner->callbacks().failed &&
      !(self.immediateInstall || self.installReply)) {
    _owner->callbacks().failed.Run();
  }
}

// SPUUserDriver: reached when Sparkle does not download by itself (automatic
// checks off) or finds a download from a previous session.

- (void)showUpdatePermissionRequest:(id)request reply:(void (^)(id))reply {
  // Not asked (updaterShouldPromptForPermissionToCheckForUpdates:).
}

- (void)showUserInitiatedUpdateCheckWithCancellation:(void (^)(void))cancel {
}

- (void)showUpdateFoundWithAppcastItem:(id<BroSUAppcastItem>)item
                                 state:(id<BroSPUUserUpdateState>)state
                                 reply:(void (^)(NSInteger))reply {
  if (state.stage == kStageNotDownloaded) {
    reply(kChoiceInstall);  // Downloaded now, then ready (below).
    return;
  }
  self.installReply = reply;
  [self readyWithItem:item];
}

- (void)showUpdateReleaseNotesWithDownloadData:(id)downloadData {
}

- (void)showUpdateReleaseNotesFailedToDownloadWithError:(NSError*)error {
}

- (void)showUpdateNotFoundWithError:(NSError*)error
                    acknowledgement:(void (^)(void))acknowledgement {
  acknowledgement();
}

- (void)showUpdaterError:(NSError*)error
         acknowledgement:(void (^)(void))acknowledgement {
  acknowledgement();
}

- (void)showDownloadInitiatedWithCancellation:(void (^)(void))cancellation {
}

- (void)showDownloadDidReceiveExpectedContentLength:(uint64_t)length {
}

- (void)showDownloadDidReceiveDataOfLength:(uint64_t)length {
}

- (void)showDownloadDidStartExtractingUpdate {
}

- (void)showExtractionReceivedProgress:(double)progress {
}

- (void)showReadyToInstallAndRelaunch:(void (^)(NSInteger))reply {
  self.installReply = reply;
  if (_owner && _owner->callbacks().ready) {
    // The version is the one UpdateChecker found.
    _owner->callbacks().ready.Run(std::string(), std::string(), std::string(),
                                  0);
  }
}

- (void)showInstallingUpdateWithApplicationTerminated:(BOOL)terminated
                          retryTerminatingApplication:(void (^)(void))retry {
}

- (void)showUpdateInstalledAndRelaunched:(BOOL)relaunched
                         acknowledgement:(void (^)(void))acknowledgement {
  acknowledgement();
}

- (void)showUpdateInFocus {
}

- (void)dismissUpdateInstallation {
  // The session that offered the version is over.
  self.installReply = nil;
}

@end

namespace bro {

struct SparkleUpdater::State {
  BroSparkleDriver* __strong driver;
};

namespace {

// Loads Bro.app/Contents/Frameworks/Sparkle.framework, if there.
bool LoadSparkle() {
  NSString* path = [NSBundle.mainBundle.privateFrameworksPath
      stringByAppendingPathComponent:@"Sparkle.framework"];
  NSBundle* bundle = [NSBundle bundleWithPath:path];
  if (!bundle) {
    return false;
  }
  NSError* error = nil;
  if (![bundle loadAndReturnError:&error]) {
    LOG(ERROR) << "Bro: Sparkle "
               << base::SysNSStringToUTF8(error.localizedDescription);
    return false;
  }
  return NSClassFromString(@"SPUUpdater") != nil;
}

}  // namespace

// static
void SparkleUpdater::Create(
    const GURL& feed,
    Callbacks callbacks,
    base::OnceCallback<void(std::unique_ptr<SparkleUpdater>)> done) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::BEST_EFFORT},
      base::BindOnce(&LoadSparkle),
      base::BindOnce(
          [](GURL feed, Callbacks callbacks,
             base::OnceCallback<void(std::unique_ptr<SparkleUpdater>)> done,
             bool loaded) {
            if (!loaded) {
              std::move(done).Run(nullptr);
              return;
            }
            // Sparkle checks the protocols by name: the driver takes them
            // on.
            for (const char* name : {"SPUUserDriver", "SPUUpdaterDelegate"}) {
              if (Protocol* protocol = objc_getProtocol(name)) {
                class_addProtocol([BroSparkleDriver class], protocol);
              }
            }
            auto state = std::make_unique<State>();
            std::unique_ptr<SparkleUpdater> updater(
                new SparkleUpdater(std::move(callbacks), std::move(state)));
            BroSparkleDriver* driver =
                [[BroSparkleDriver alloc] initWithOwner:updater.get()];
            driver.feed = base::SysUTF8ToNSString(feed.spec());
            updater->state()->driver = driver;
            id<BroSPUUpdater> spu = [(id<BroSPUUpdater>)[NSClassFromString(
                @"SPUUpdater") alloc]
                initWithHostBundle:NSBundle.mainBundle
                 applicationBundle:NSBundle.mainBundle
                        userDriver:driver
                          delegate:driver];
            NSError* error = nil;
            if (!spu || ![spu startUpdater:&error]) {
              LOG(ERROR) << "Bro: Sparkle "
                         << base::SysNSStringToUTF8(
                                error.localizedDescription ?: @"");
              std::move(done).Run(nullptr);
              return;
            }
            driver.updater = spu;
            std::move(done).Run(std::move(updater));
          },
          feed, std::move(callbacks), std::move(done)));
}

SparkleUpdater::SparkleUpdater(Callbacks callbacks,
                               std::unique_ptr<State> state)
    : callbacks_(std::move(callbacks)), state_(std::move(state)) {}

SparkleUpdater::~SparkleUpdater() = default;

void SparkleUpdater::SetAutomatic(bool automatic) {
  id<BroSPUUpdater> updater = state_->driver.updater;
  if (updater.automaticallyChecksForUpdates != automatic) {
    updater.automaticallyChecksForUpdates = automatic;
  }
  if (automatic && !updater.automaticallyDownloadsUpdates) {
    updater.automaticallyDownloadsUpdates = YES;
  }
}

void SparkleUpdater::CheckInBackground() {
  id<BroSPUUpdater> updater = state_->driver.updater;
  if (!updater.sessionInProgress) {
    [updater checkForUpdatesInBackground];
  }
}

bool SparkleUpdater::ready() const {
  return state_->driver.immediateInstall || state_->driver.installReply;
}

void SparkleUpdater::InstallNow() {
  BroSparkleDriver* driver = state_->driver;
  if (!ready()) {
    return;
  }
  // Back with its windows: Sparkle quits Bro, installs, relaunches it, and
  // Chromium restores the last session after a restart. (Not
  // kRestartLastSessionOnShutdown: Chromium would relaunch itself as well,
  // before the installation.)
  if (PrefService* local_state = g_browser_process
                                     ? g_browser_process->local_state()
                                     : nullptr) {
    local_state->SetBoolean(prefs::kWasRestarted, true);
  }
  if (driver.immediateInstall) {
    void (^install)(void) = driver.immediateInstall;
    driver.immediateInstall = nil;
    install();
  } else {
    void (^reply)(NSInteger) = driver.installReply;
    driver.installReply = nil;
    reply(kChoiceInstall);
  }
}

}  // namespace bro
