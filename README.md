# Bro

A light, Arc-style browser for the Mac, built on Chromium, and its companion app for iPhone.

Vertical tabs sorted in Spaces, pinned sites, favorites as buttons, a command bar, splits, Little Bro for links from other apps, a built-in ad blocker, and Apple Intelligence on the Mac for tidying tabs and summing up pages. Lightness comes first: inactive tabs are frozen to free memory, and Bro is set up not to contact Google on its own (`scripts/netcheck.sh` checks it).

- Download and news: [browith.me](https://browith.me)
- Help, bugs and ideas: [Discord](https://discord.gg/QzWRFNEJHq)

The only official builds are the ones on browith.me, signed and notarized by Apple. See [TRADEMARKS.md](TRADEMARKS.md) before you share a build of your own.

## What's in this repository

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

## Building on a Mac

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

### Changing Chromium

1. Edit the files in `chromium/src` (branch `bro`).
2. Commit: one commit becomes one patch.
3. Write the patches back with `./scripts/export-patches.sh`.

The name, translations and icons are not in `patches/`: `scripts/patch.sh` makes them again each time from `app/branding/`, with `scripts/rebrand.py`.

## Building Bro for iPhone

You need Xcode and [XcodeGen](https://github.com/yonaskolb/XcodeGen) (`brew install xcodegen`).

```bash
./scripts/ios-build.sh sim --run   # builds and runs it in the iOS Simulator
./scripts/ios-test.sh              # runs the tests, then builds for the simulator
```

To run it on your own iPhone, or to use iCloud sync, set your Apple team in `ios/project.yml` (`DEVELOPMENT_TEAM`) and change the bundle identifier and the iCloud container, which belong to the official app.

## Checking that Bro doesn't call Google

```bash
./scripts/netcheck.sh dev
```

It runs Bro on a new profile for 60 seconds and lists every server it contacted.

## Contributing

Bug reports and ideas are welcome on the Discord. Bro is made by a very small team: pull requests are read, but few are merged, so please talk about a change on the Discord before you write it.

## License

Bro's own code and its patches are under the [MIT License](LICENSE). Chromium keeps its own licenses. The Sora font is under the SIL Open Font License (`app/onboarding/fonts/OFL.txt`, `ios/Bro/Resources/Fonts/Sora-OFL.txt`).

The Bro name and logo are not covered by these licenses: see [TRADEMARKS.md](TRADEMARKS.md). Neither are the icons of other sites shown in the welcome screens and demo data (`app/onboarding/favicons/`, `ios/Bro/Resources/SiteIcons/`), which belong to those sites.
