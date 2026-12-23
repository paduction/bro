#ifndef BRO_BROWSER_SPACES_SPACES_PREFS_H_
#define BRO_BROWSER_SPACES_SPACES_PREFS_H_

#include <array>
#include <string>
#include <vector>

#include "bro/browser/spaces/pinned_entries.h"
#include "base/containers/span.h"
#include "third_party/skia/include/core/SkColor.h"

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::spaces {

// The ad blocker's count of the day, kept across restarts: {day, count}.
inline constexpr char kAdblockTodayPref[] = "bro.adblock_today";

// List of {id, name, hue, icon, pinned} dictionaries, in display order.
inline constexpr char kSpacesPref[] = "bro.spaces";
// Whether the onboarding was shown (at the first launch).
inline constexpr char kOnboardingDonePref[] = "bro.onboarding_done";
// The last "Quoi de neuf" shown (ui/onboarding.h, kNews).
inline constexpr char kNewsSeenPref[] = "bro.news_seen";
// History stays shared by every Space, each visit tagged with its Space so
// that it can be filtered by Space: Chromium's visit `app_id` (only used on
// Android) holds this prefix and the Space's id; favorites' visits have none.
inline constexpr char kHistoryTagPrefix[] = "bro-space:";

// Whether Bro looks for new versions by itself (Réglages de Bro).
inline constexpr char kCheckForUpdatesPref[] = "bro.check_for_updates";
// The shelf's "Vider la liste" (ui/shelf.h): its box leaves out the
// downloads finished before then.
inline constexpr char kDownloadsClearedPref[] = "bro.downloads_cleared";
// The page captures saved ({path, time}, most recent first), for the library
// (bro/browser/ui/library_panel.h).
inline constexpr char kCapturesPref[] = "bro.captures";
// The reading mode's settings (reader_mode.h): {"size": 0…6, "font":
// "serif" | "sans", "theme": "auto" | "light" | "sepia" | "dark"}.
inline constexpr char kReaderPref[] = "bro.reader";
// The PiP player was docked in the sidebar last ("Ancrer dans la barre
// latérale", pip_hook.h): the next one docks itself.
inline constexpr char kPipDockedPref[] = "bro.pip_docked";
// The Spaces' colors were moved once onto the wheel's dots, 36° apart
// (before, the dots were the design system's uneven hues).
inline constexpr char kSpaceHuesSpacedPref[] = "bro.space_hues_spaced";
// The Spaces were made to share the profile's sign-ins (cookies), as Arc's
// do, once: before, each new one kept its own (space_partitions.h).
inline constexpr char kSignInsSharedPref[] = "bro.sign_ins_shared";
// The storage partitions the Spaces left then, whose cookies are still to
// join the profile's (MergeSignIns); their directories stay until then.
inline constexpr char kPartitionsToMergePref[] = "bro.partitions_to_merge";
// The Spaces' profiles besides the common one ({id, name}, in the order they
// were made): profiles/space_profiles.h.
inline constexpr char kSpaceProfilesPref[] = "bro.profiles";
// In a Space's profile: it has had its first settings, the common one's.
inline constexpr char kProfileMadePref[] = "bro.profile_made";
// Whether the sidebar shows its extensions row (the grid button toggles it).
inline constexpr char kExtensionsRowPref[] = "bro.extensions_row";
// The pages' bars (ui/page_bar.h) show, with the address; off (⇧⌘D), it is in
// the sidebar.
inline constexpr char kPageToolbarPref[] = "bro.page_toolbar";
// The sites whose bar shows the whole address and the developer's tools:
// {host: whether it does}, where the user chose (IsDevModeOn()).
inline constexpr char kDevModeSitesPref[] = "bro.dev_mode_sites";
// Every extension was put in the row once (later ones go there as they come).
inline constexpr char kExtensionsAllPinnedPref[] = "bro.extensions_all_pinned";
// The user hid the sidebar (sidebar_hide.h): new windows open without it.
inline constexpr char kSidebarHiddenPref[] = "bro.sidebar_hidden";
// Netflix, Disney+, Spotify… with macOS's engine (webkit/webkit_hook.h); the
// sites the user chose an engine for, {site: whether it is that one}, and
// those where the offer to open them with it was declined
// (webkit/webkit_choices.h).
inline constexpr char kWebKitSitesPref[] = "bro.webkit_sites";
inline constexpr char kWebKitChoicesPref[] = "bro.webkit_choices";
inline constexpr char kWebKitDeclinedPref[] = "bro.webkit_declined";
// Documents downloaded with a name that says nothing get a clear one
// (ui/download_names.h).
inline constexpr char kAiFileNamesPref[] = "bro.ai_file_names";
// A link's page in a few words, ⇧ held over it (ui/link_preview.h), and the
// tabs' long titles shortened (ui/short_titles.h): until the user chooses, on
// where Apple's model answers (ai::IsFeatureOn()).
inline constexpr char kAiLinkPreviewPref[] = "bro.ai_link_preview";
inline constexpr char kAiShortTitlesPref[] = "bro.ai_short_titles";
// "Me prévenir si la page change" (ui/page_watcher.h), and the pages watched
// (ai/page_watch.h).
inline constexpr char kPageWatchPref[] = "bro.page_watch";
inline constexpr char kPageWatchesPref[] = "bro.page_watches";
// "ouvre …" in the command bar goes to the first result (ai/instant_link.h).
inline constexpr char kInstantLinksPref[] = "bro.instant_links";
// The icon chosen for Bro in the Dock (ui/app_icon.h); empty: the classic one.
inline constexpr char kAppIconPref[] = "bro.app_icon";
// Invitations (ui/invites.h): the code of the user's link, once they shared
// it, and the installations it brought; when this Bro was installed (empty
// for those from before the invitations), the code it came from, the number
// it has yet to send the site, and what the user is yet to be told.
inline constexpr char kInviteCodePref[] = "bro.invite.code";
inline constexpr char kInviteCountPref[] = "bro.invite.count";
inline constexpr char kInviteInstalledPref[] = "bro.invite.installed";
inline constexpr char kInviteFromPref[] = "bro.invite.from";
inline constexpr char kInviteToTellPref[] = "bro.invite.to_tell";
inline constexpr char kInviteNewsPref[] = "bro.invite.news";
// Light (1), dark (2), or as macOS (0) (ui/appearance.h).
inline constexpr char kAppearancePref[] = "bro.appearance";
// Tips at the right moment (ui/tips.h): on unless turned off in Bro's
// settings; those already shown (their ids), and when the last one showed
// (one a day at most).
inline constexpr char kTipsEnabledPref[] = "bro.tips.enabled";
inline constexpr char kTipsSeenPref[] = "bro.tips.seen";
inline constexpr char kTipsLastPref[] = "bro.tips.last";
// iCloud sync with the iPhone (bro/browser/sync, docs/SYNC.md): on unless
// turned off in Bro's settings.
inline constexpr char kSyncEnabledPref[] = "bro.sync.enabled";
// The shared settings as last synced: those Bro Mac uses are its own prefs
// (bro_sync_service.cc), the others (another device's) are kept here and
// handed back as they came.
inline constexpr char kSyncSettingsPref[] = "bro.sync.settings";
// AI assistants (bro/browser/ui/mcp_server.h): Claude and others may read
// Bro's tabs and pages (off by default), and act on them (open, close, sort
// tabs) with the second one, and in the pages (click, type…) with the third,
// once the user agrees in each session (mcp_control.h).
inline constexpr char kMcpEnabledPref[] = "bro.mcp.enabled";
inline constexpr char kMcpActionsPref[] = "bro.mcp.actions";
inline constexpr char kMcpControlPref[] = "bro.mcp.control";
// "Accepter les cookies automatiquement" (bro/browser/ui/cookie_consent.h):
// on, Bro accepts the cookie banners that cannot be refused; asked, the
// user answered the card (or used the switch): it never shows again.
inline constexpr char kCookieAutoAcceptPref[] = "bro.cookies.auto_accept";
inline constexpr char kCookieAutoAcceptAskedPref[] =
    "bro.cookies.auto_accept_asked";
// The user's own ad-blocking rules ("Mes filtres"), one per line.
inline constexpr char kAdblockUserFiltersPref[] = "bro.adblock.user_filters";

struct Space {
  std::string id;
  std::string name;
  // OKLCH hue angle; lightness and chroma are fixed by the design system.
  int hue = 295;
  PinnedTree pinned;
  // A line icon's name (see bro::SpaceIconNames()); empty: a plain pastille.
  std::string icon;
  // Its storage partition (space_partitions.h): empty, the profile's (every
  // Space's, unless separated), its own (its id, "Connexions séparées") or
  // another Space's (sign-ins shared with it).
  std::string partition;
  // How strongly its colors tint the window: kTintSoft to kTintVivid.
  int intensity = 1;
  // Its search engine (a keyword of Chromium's search engines, "google.com");
  // empty: the browser's default.
  std::string search;
  // Its own favorites (favorites.h: those of `space` its id) in the grid,
  // instead of the ones every other Space shares.
  bool own_favorites = false;
  // Its own ambiance (SpaceTint::theme()); 0: the automatic one.
  int theme = 0;
  // Its profile (SpaceProfile::id): its sign-ins, history, passwords and
  // extensions; empty: the common one.
  std::string profile;
};

// A profile the user made for some Spaces, as Arc's.
struct SpaceProfile {
  std::string id;
  std::string name;
};

// A Space's ambiance: its color tints the window from the top, fading into
// another at the bottom, each with its own strength.
struct SpaceTint {
  // The strongest; 0: the window's own grey.
  static constexpr int kMaxStrength = 31;

  // What a Space says: without a `theme` of its own (0), from before it could
  // have one, its color at one of the three intensities, then a neighbor
  // (CompanionHue()). Any number gives a tint that can be drawn.
  static SpaceTint For(int hue, int intensity, int theme);
  // Back: one number, which syncs like the Space's hue. The end's hue counts
  // from the first, so that they turn together; and the nearest intensity,
  // for an older Bro.
  int theme() const;
  int intensity() const;

  friend bool operator==(const SpaceTint&, const SpaceTint&) = default;

  int hue = 0;
  int strength = 0;
  int end_hue = 0;
  int end_strength = 0;
};
inline constexpr int kTintSoft = 0;
inline constexpr int kTintNormal = 1;
inline constexpr int kTintVivid = 2;
// The hue a Space's gradient ends with on its own: a neighbor of `hue`,
// warmer for cool colors and redder for warm ones.
int CompanionHue(int hue);

// The ready-made ones of "Couleur et ambiance".
struct TintPreset {
  // French (Tr()).
  const char16_t* name;
  SpaceTint tint;
};
base::span<const TintPreset> TintPresets();

// The Space hues offered by "Couleur et ambiance…" (the wheel's magnetic
// dots): ten, 36° apart, from Perso's violet.
inline constexpr std::array<int, 10> kSpaceHues = {295, 259, 223, 187, 151,
                                                   115, 79,  43,  7,   331};

// And neutrals, after them: no hue, only a lightness (OKLCH chroma 0),
// stored as these values (beyond a hue's 0–359).
inline constexpr int kNeutralGray = 1000;
inline constexpr int kNeutralGraphite = 1001;
inline constexpr int kNeutralBlack = 1002;
inline constexpr std::array<int, 3> kSpaceNeutrals = {
    kNeutralGray, kNeutralGraphite, kNeutralBlack};

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

// The kSpaceHues dot nearest to `hue` (a hue, not a neutral).
int NearestSpaceHue(int hue);

// Never empty: seeds "Perso" and "Travail" on first use.
std::vector<Space> LoadSpaces(PrefService* prefs);
void SaveSpaces(PrefService* prefs, const std::vector<Space>& spaces);

std::vector<SpaceProfile> LoadSpaceProfiles(PrefService* prefs);
void SaveSpaceProfiles(PrefService* prefs,
                       const std::vector<SpaceProfile>& profiles);
// The favorites every Space of `profile` shares (Favorite::space_id): "" for
// the common one's.
std::string SharedFavoritesOf(const std::string& profile);
// The profile a tab of Space `space_id` belongs in, or of the favorite
// `favorite_id` when it is one's.
std::string ProfileOfTab(PrefService* prefs,
                         const std::string& space_id,
                         const std::string& favorite_id);

// A new Space with the next unused hue from the design system's palette.
Space MakeNewSpace(const std::vector<Space>& existing);

// oklch(0.62 0.17 hue), the Space accent; a neutral's grey.
SkColor AccentColor(int hue);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_SPACES_PREFS_H_
