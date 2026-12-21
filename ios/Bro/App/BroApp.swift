import BroKit
import AVFoundation
import SwiftUI

@main
struct BroApp: App {
  @UIApplicationDelegateAdaptor private var delegate: AppDelegate
  @State private var browser = Browser()

  init() {
    // Sound goes on with the screen locked or in another app, as in Safari.
    try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
    // Sync's first test (docs/SYNC.md, S0): writes and reads iCloud.
    if ProcessInfo.processInfo.arguments.contains("-bro-sync-probe") {
      Task { await CloudProbe.run(device: "iphone") }
    }
  }
  @Environment(\.scenePhase) private var scenePhase

  var body: some Scene {
    WindowGroup {
      RootView()
        .environment(browser)
        .onReceive(NotificationCenter.default.publisher(
          for: UIApplication.didReceiveMemoryWarningNotification)) { _ in
          browser.freezeForMemory()
        }
    }
    .onChange(of: scenePhase) { _, phase in
      if phase != .active { browser.saveAll() }
      // Back in front: what the Mac changed meanwhile.
      if phase == .active { Task { await browser.cloud?.syncNow() } }
    }
  }
}

/// iCloud's notifications (a change made on the Mac): CloudKit's sync
/// engine handles them once the app is registered.
final class AppDelegate: NSObject, UIApplicationDelegate {
  func application(_ application: UIApplication,
                   didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]?)
    -> Bool
  {
    application.registerForRemoteNotifications()
    return true
  }
}
