# The Bro name and logo

The code is open; the name and the logo are not.

"Bro", the Bro logo and its icons (the files in `app/branding/` and the images made from them) identify the official builds published on [browith.me](https://browith.me). The licenses of this repository don't give the right to use them.

You can:

- build Bro from this code for yourself, as it is, logo included;
- say that your project is "based on Bro" or "a fork of Bro".

You can't, without written permission:

- share a build of your own under the Bro name or with the Bro logo;
- use the name or the logo in a way that suggests your project or build comes from Bro.

If you share a modified version, give it another name and another icon: `app/branding/BRANDING` and `app/branding/logo.py` hold both, and `scripts/patch.sh` applies them. For the iPhone app, change the name in `ios/project.yml` (`CFBundleDisplayName`), the icons in `ios/Bro/Resources/Assets.xcassets`, and the bundle identifier and iCloud container, which are the official app's.

Questions: contact@browith.me
