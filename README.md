<p align="center">
  <img src="app/branding/icon.svg" width="128" height="128" alt="Bro">
</p>

<h1 align="center">Bro</h1>

<p align="center">
  <b>The browser that keeps your tabs in order.</b><br>
  Spaces, a vertical sidebar and split view on the Mac. The same Spaces on your iPhone.<br>
  Built on Chromium, free, and open source.
</p>

<p align="center">
  <a href="https://browith.me/download/"><b>Download for Mac</b></a>
  ·
  <a href="https://browith.me">Website</a>
  ·
  <a href="https://discord.gg/QzWRFNEJHq">Discord</a>
  ·
  <a href="#build-it-yourself">Build it yourself</a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-7c5cff" alt="MIT License"></a>
  <img src="https://img.shields.io/badge/macOS-13%2B%20·%20Apple%20silicon-111111?logo=apple&logoColor=white" alt="macOS 13 or later, Apple silicon">
  <img src="https://img.shields.io/badge/iPhone-iOS%2026-111111?logo=apple&logoColor=white" alt="iPhone, iOS 26">
  <img src="https://img.shields.io/badge/engine-Chromium-4285F4?logo=googlechrome&logoColor=white" alt="Chromium">
  <a href="https://discord.gg/QzWRFNEJHq"><img src="https://img.shields.io/badge/Discord-join-5865F2?logo=discord&logoColor=white" alt="Join the Discord"></a>
</p>

<p align="center">
  <img src=".github/assets/mac-spaces.jpg" alt="Bro on the Mac: favorites, the Personal Space with its folders, and today's tabs" width="100%">
</p>

## Why Bro

Most browsers pile up tabs and leave the sorting to you. Bro does it for you. Each part of your life gets its own Space, with its own tabs, folders and color. The sites you keep live in the sidebar, the day's other tabs are archived on their own, and Apple Intelligence gathers today's tabs by subject in one click. At the end of the day, you can still read your sidebar.

If you loved Arc's sidebar and Spaces, Bro will feel like home: import from Arc in one click, and keep going. And because the code is here, under the MIT License, Bro doesn't depend on the plans of one company.

## Features

### Everything in its place

- **Spaces**: personal, work, a client project… Each one keeps its own tabs, folders and color. Swipe on the trackpad to go from one to the next.
- **A vertical sidebar**: pinned sites and folders on top, today's tabs below, archived after a while unless you keep them.
- **Favorites as buttons**: your most used sites, always there, in every Space. One favorite can hold up to 4 pages of the same site.
- **Tidy**: Apple Intelligence sorts today's tabs into small folders by subject. It runs on your Mac: nothing is sent anywhere.
- **Only what's open**: a filter hides the pinned sites you closed, and shows what's actually running.

### Faster around the web

- **⌘T, one bar for everything**: open a site, find a tab in any Space, search your history, run an action.
- **Split view**: up to 4 pages side by side. Drag a tab to the edge of a page.
- **Little Bro**: links from your other apps open in a small window over everything. Keep it as a tab, or let it go.
- **Link previews and summaries**: hold ⇧ over a link to see its title, its image and a summary. Sum up a long page in a few lines.
- **Picture in picture that follows you**: a video keeps playing in a small window, or docked in the sidebar.
- **Any tab, on any screen**: send a tab to its own window on the screen you choose. Bro remembers your windows and screens.

### Quiet by default

- **Ads and trackers blocked** from the first launch, YouTube's video ads included. Cookie banners are declined for you.
- **Sleeping tabs**: a tab you stop using frees its memory, and picks up where you left it.
- **No calls to Google of its own**: Bro is set up not to contact Google by itself. [`scripts/netcheck.sh`](#checking-that-bro-doesnt-call-google) lists every server it talks to.
- **Sync through your own iCloud**: Spaces, pinned sites, favorites, open tabs and 90 days of history, between your Mac and your iPhone. No account to create, nothing on our servers.

### Make it yours

- **Boosts**: change how a site looks, with your own colors and CSS.
- **The Library**: downloads, media, archived tabs, Boosts and Spaces, each with its own search.
- **Chrome extensions**: Bro runs on Chromium, so extensions from the Chrome Web Store work.
- **Import in one click** from Arc, Zen, Safari, Firefox, Chrome and others.
- **Light, dark or like your Mac**, in English and French.

<table>
  <tr>
    <td width="33%"><img src=".github/assets/mac-work.jpg" alt="The Work Space, with its own folders, tabs and color"></td>
    <td width="33%"><img src=".github/assets/mac-tidy.jpg" alt="Today's tabs sorted by subject with Tidy"></td>
    <td width="33%"><img src=".github/assets/mac-command-bar.jpg" alt="The ⌘T bar finding a site, its tabs and actions"></td>
  </tr>
  <tr>
    <td align="center">A Space for work</td>
    <td align="center">Today's tabs, tidied</td>
    <td align="center">Everything starts with ⌘T</td>
  </tr>
</table>

## Bro for iPhone

Your Spaces, your pinned sites and your favorites, in your pocket. Made for one hand: everything happens on the bar at the bottom.

- **Swipe the bar** left or right to go from one tab to the next.
- **Pull the bar up** for a new tab, **pull the page down** to reload it.
- **The bar steps aside** while you read, and comes back as soon as you scroll up.
- **Swipe a tab to the right** to make it a favorite.
- **Ads and trackers blocked**, page by page, with what was stopped.
- **Continue on the Mac**: send the page you're reading to your Mac.

<p align="center">
  <img src=".github/assets/iphone-spaces.jpg" width="24%" alt="A Space for every side of you">
  <img src=".github/assets/iphone-swipe.jpg" width="24%" alt="Swipe the bar to change tab">
  <img src=".github/assets/iphone-new-tab.jpg" width="24%" alt="Pull the bar up for a new tab">
  <img src=".github/assets/iphone-sync.jpg" width="24%" alt="Sorted on your Mac, ready on iPhone">
</p>

## Download

- **Mac**: [browith.me/download](https://browith.me/download/). Free. macOS 13 Ventura or later, on an Apple silicon Mac (M1 or later). Bro updates itself.
- **iPhone**: coming soon to the App Store.

The only official builds are the ones on browith.me, signed and notarized by Apple. See [TRADEMARKS.md](TRADEMARKS.md) before you share a build of your own.

## Community

Questions, bugs, ideas: come and talk on the [Discord](https://discord.gg/QzWRFNEJHq). New versions are announced there first.

## Build it yourself

### What's in this repository

```
CHROMIUM_VERSION     the Chromium version Bro is built on
patches/             Bro's changes to Chromium, one file per commit
app/                 Bro's own code (C++ and Chromium views), linked into Chromium as //bro
build/args/          GN settings per platform and configuration
scripts/             set up, fetch, patch, build, run, package
ios/                 Bro for iPhone (SwiftUI); ios/Packages/BroKit is the iCloud
                     sync, which the Mac build uses too
shared/              test data shared by the Mac and the iPhone
```

### Bro for Mac

You need an Apple silicon Mac, Xcode, more than 100 GB of free disk space, and a few hours for the first build.

```bash
./scripts/doctor.sh      # checks the machine
./scripts/bootstrap.sh   # installs depot_tools
./scripts/fetch.sh       # gets Chromium (about 45 GB, 1 to 2 hours)
./scripts/patch.sh       # applies Bro's patches and its name and icons
./scripts/build.sh dev   # builds (the first time takes several hours)
./scripts/run.sh dev     # runs Bro on a throwaway profile
```

`./scripts/build.sh release` makes the optimized build. `./scripts/package-dmg.sh` turns it into a DMG, signed only if a Developer ID certificate is in your keychain.

#### Changing Chromium

1. Edit the files in `chromium/src` (branch `bro`).
2. Commit: one commit becomes one patch.
3. Write the patches back with `./scripts/export-patches.sh`.

The name, translations and icons are not in `patches/`: `scripts/patch.sh` makes them again each time from `app/branding/`, with `scripts/rebrand.py`.

### Bro for iPhone

You need Xcode and [XcodeGen](https://github.com/yonaskolb/XcodeGen) (`brew install xcodegen`).

```bash
./scripts/ios-build.sh sim --run   # builds and runs it in the iOS Simulator
./scripts/ios-test.sh              # runs the tests, then builds for the simulator
```

To run it on your own iPhone, or to use iCloud sync, set your Apple team in `ios/project.yml` (`DEVELOPMENT_TEAM`) and change the bundle identifier and the iCloud container, which belong to the official app.

### Checking that Bro doesn't call Google

```bash
./scripts/netcheck.sh dev
```

It runs Bro on a new profile for 60 seconds and lists every server it contacted.

## Contributing

Bug reports and ideas are welcome on the [Discord](https://discord.gg/QzWRFNEJHq). Bro is made by a very small team: pull requests are read, but few are merged, so please talk about a change on the Discord before you write it.

## License

Bro's own code and its patches are under the [MIT License](LICENSE). Chromium keeps its own licenses. The Sora font is under the SIL Open Font License (`app/onboarding/fonts/OFL.txt`, `ios/Bro/Resources/Fonts/Sora-OFL.txt`).

The Bro name and logo are not covered by these licenses: see [TRADEMARKS.md](TRADEMARKS.md). Neither are the icons of other sites shown in the welcome screens, the demo data and the screenshots (`app/onboarding/favicons/`, `ios/Bro/Resources/SiteIcons/`), which belong to those sites.
