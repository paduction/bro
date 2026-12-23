#include "bro/browser/spaces/spaces_prefs.h"

#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/layouts.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/boosts/boost_rules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "base/values.h"
#include "bro/browser/shortcuts/shortcuts_prefs.h"
#include "bro/browser/ui/bro_strings.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace bro::spaces {

namespace {

constexpr int kPersoHue = 295;
constexpr int kTravailHue = 259;
// Hues proposed for new Spaces, in order (of kSpaceHues): green, orange,
// amber, pink, azure, red.
constexpr int kNewSpaceHues[] = {151, 43, 79, 331, 223, 7};

Space Make(std::string name, int hue) {
  return Space{base::Uuid::GenerateRandomV4().AsLowercaseString(),
               std::move(name), hue, {}};
}

// A profile's id names its folder, and may come from another Mac: only what
// AddSpaceProfile() makes.
bool IsProfileId(std::string_view id) {
  return !id.empty() && id.size() <= 64 &&
         std::ranges::all_of(id, [](char c) {
           return base::IsAsciiLower(c) || base::IsAsciiDigit(c) || c == '-';
         });
}

uint8_t ToSrgbByte(double linear) {
  linear = std::clamp(linear, 0.0, 1.0);
  const double srgb = linear <= 0.0031308
                          ? 12.92 * linear
                          : 1.055 * std::pow(linear, 1 / 2.4) - 0.055;
  return static_cast<uint8_t>(std::lround(255 * srgb));
}

}  // namespace

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kSpacesPref);
  registry->RegisterDictionaryPref(kAdblockTodayPref);
  registry->RegisterBooleanPref(kOnboardingDonePref, false);
  registry->RegisterIntegerPref(kNewsSeenPref, 0);
  registry->RegisterBooleanPref(kCheckForUpdatesPref, true);
  registry->RegisterBooleanPref(kExtensionsRowPref, true);
  registry->RegisterBooleanPref(kPageToolbarPref, true);
  registry->RegisterDictionaryPref(kDevModeSitesPref);
  registry->RegisterBooleanPref(kPipDockedPref, false);
  registry->RegisterBooleanPref(kSpaceHuesSpacedPref, false);
  registry->RegisterBooleanPref(kSignInsSharedPref, false);
  registry->RegisterListPref(kPartitionsToMergePref);
  registry->RegisterListPref(kSpaceProfilesPref);
  registry->RegisterBooleanPref(kProfileMadePref, false);
  registry->RegisterBooleanPref(kExtensionsAllPinnedPref, false);
  registry->RegisterBooleanPref(kSidebarHiddenPref, false);
  registry->RegisterBooleanPref(kWebKitSitesPref, true);
  registry->RegisterDictionaryPref(kWebKitChoicesPref);
  registry->RegisterListPref(kWebKitDeclinedPref);
  registry->RegisterBooleanPref(kAiFileNamesPref, false);
  registry->RegisterBooleanPref(kAiLinkPreviewPref, false);
  registry->RegisterBooleanPref(kAiShortTitlesPref, false);
  registry->RegisterBooleanPref(kPageWatchPref, true);
  registry->RegisterListPref(kPageWatchesPref);
  registry->RegisterBooleanPref(kInstantLinksPref, true);
  registry->RegisterStringPref(kAppIconPref, std::string());
  registry->RegisterStringPref(kInviteCodePref, std::string());
  registry->RegisterIntegerPref(kInviteCountPref, 0);
  registry->RegisterTimePref(kInviteInstalledPref, base::Time());
  registry->RegisterStringPref(kInviteFromPref, std::string());
  registry->RegisterStringPref(kInviteToTellPref, std::string());
  registry->RegisterIntegerPref(kInviteNewsPref, 0);
  registry->RegisterIntegerPref(kAppearancePref, 0);
  registry->RegisterBooleanPref(kTipsEnabledPref, true);
  registry->RegisterListPref(kTipsSeenPref);
  registry->RegisterTimePref(kTipsLastPref, base::Time());
  registry->RegisterTimePref(kDownloadsClearedPref, base::Time());
  registry->RegisterListPref(kCapturesPref);
  registry->RegisterDictionaryPref(kReaderPref);
  registry->RegisterDictionaryPref(boosts::kBoostsPref);
  registry->RegisterBooleanPref(kSyncEnabledPref, true);
  registry->RegisterBooleanPref(kMcpEnabledPref, false);
  registry->RegisterBooleanPref(kMcpActionsPref, false);
  registry->RegisterBooleanPref(kMcpControlPref, false);
  registry->RegisterBooleanPref(kCookieAutoAcceptPref, false);
  registry->RegisterBooleanPref(kCookieAutoAcceptAskedPref, false);
  registry->RegisterStringPref(kAdblockUserFiltersPref, std::string());
  registry->RegisterDictionaryPref(kSyncSettingsPref);
  RegisterFavoritesPrefs(registry);
  RegisterArchivePrefs(registry);
  RegisterLinkRulesPrefs(registry);
  RegisterLayoutsPrefs(registry);
  shortcuts::RegisterShortcutsPrefs(registry);
}

std::vector<Space> LoadSpaces(PrefService* prefs) {
  std::vector<Space> spaces;
  for (const base::Value& item : prefs->GetList(kSpacesPref)) {
    const base::DictValue* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString("id");
    const std::string* name = dict->FindString("name");
    if (!id || !name) {
      continue;
    }
    const std::string* icon = dict->FindString("icon");
    const std::string* partition = dict->FindString("partition");
    const std::string* search = dict->FindString("search");
    const std::string* profile = dict->FindString("profile");
    spaces.push_back({*id, *name, dict->FindInt("hue").value_or(kPersoHue),
                      PinnedTreeFromValue(dict->FindList("pinned")),
                      icon ? *icon : std::string(),
                      partition ? *partition : std::string(),
                      std::clamp(dict->FindInt("intensity").value_or(kTintNormal),
                                 kTintSoft, kTintVivid),
                      search ? *search : std::string(),
                      dict->FindBool("own_favorites").value_or(false),
                      dict->FindInt("theme").value_or(0),
                      profile && IsProfileId(*profile) ? *profile
                                                       : std::string()});
  }
  if (spaces.empty()) {
    // In the browser's language: they are the user's to rename.
    spaces = {Make(base::UTF16ToUTF8(Tr(u"Perso")), kPersoHue),
              Make(base::UTF16ToUTF8(Tr(u"Travail")), kTravailHue)};
    SaveSpaces(prefs, spaces);
  } else if (!prefs->GetBoolean(kSpaceHuesSpacedPref)) {
    // Once: the colors chosen among the former dots go to the nearest of
    // today's (the neutrals stay).
    bool moved = false;
    for (Space& space : spaces) {
      if (space.hue >= 0 && space.hue < 360) {
        const int nearest = NearestSpaceHue(space.hue);
        moved |= nearest != space.hue;
        space.hue = nearest;
      }
    }
    if (moved) {
      SaveSpaces(prefs, spaces);
    }
  }
  prefs->SetBoolean(kSpaceHuesSpacedPref, true);
  {
    // Every Space shares the profile's sign-ins (one sign-in for all, kept
    // as it is): a Space with its own (from before, an import, or another
    // device's sync) joins them, its cookies at the next window
    // (MergeSignIns).
    ScopedListPrefUpdate to_merge(prefs, kPartitionsToMergePref);
    bool moved = false;
    for (Space& space : spaces) {
      if (space.partition.empty()) {
        continue;
      }
      if (!std::ranges::contains(*to_merge, base::Value(space.partition))) {
        to_merge->Append(space.partition);
      }
      space.partition.clear();
      moved = true;
    }
    if (moved) {
      SaveSpaces(prefs, spaces);
    }
    prefs->SetBoolean(kSignInsSharedPref, true);
  }
  return spaces;
}

int NearestSpaceHue(int hue) {
  int best = kSpaceHues[0];
  int best_distance = 360;
  for (int candidate : kSpaceHues) {
    const int d = std::abs(candidate - hue) % 360;
    const int distance = std::min(d, 360 - d);
    if (distance < best_distance) {
      best = candidate;
      best_distance = distance;
    }
  }
  return best;
}

void SaveSpaces(PrefService* prefs, const std::vector<Space>& spaces) {
  ScopedListPrefUpdate update(prefs, kSpacesPref);
  // The Spaces that ever had a profile of their own: the sync then says that
  // they are back in the common one. The others say nothing, so that a Bro
  // just updated does not undo another Mac's choice.
  std::vector<std::string> said;
  for (const base::Value& item : *update) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    if (id && dict->FindString("profile")) {
      said.push_back(*id);
    }
  }
  update->clear();
  for (const Space& space : spaces) {
    base::DictValue value;
    value.Set("id", space.id);
    value.Set("name", space.name);
    value.Set("hue", space.hue);
    value.Set("icon", space.icon);
    value.Set("partition", space.partition);
    value.Set("intensity", space.intensity);
    value.Set("search", space.search);
    value.Set("own_favorites", space.own_favorites);
    value.Set("theme", space.theme);
    if (!space.profile.empty() || std::ranges::contains(said, space.id)) {
      value.Set("profile", space.profile);
    }
    value.Set("pinned", PinnedTreeToValue(space.pinned));
    update->Append(std::move(value));
  }
}

std::vector<SpaceProfile> LoadSpaceProfiles(PrefService* prefs) {
  std::vector<SpaceProfile> profiles;
  for (const base::Value& item : prefs->GetList(kSpaceProfilesPref)) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* name = dict ? dict->FindString("name") : nullptr;
    if (id && IsProfileId(*id) && name) {
      profiles.push_back({*id, *name});
    }
  }
  // One made on another Mac comes with its Space: named after it here.
  for (const Space& space : LoadSpaces(prefs)) {
    if (!space.profile.empty() &&
        !std::ranges::contains(profiles, space.profile, &SpaceProfile::id)) {
      profiles.push_back({space.profile, space.name});
    }
  }
  return profiles;
}

void SaveSpaceProfiles(PrefService* prefs,
                       const std::vector<SpaceProfile>& profiles) {
  ScopedListPrefUpdate update(prefs, kSpaceProfilesPref);
  update->clear();
  for (const SpaceProfile& profile : profiles) {
    update->Append(base::DictValue()
                       .Set("id", profile.id)
                       .Set("name", profile.name));
  }
}

std::string SharedFavoritesOf(const std::string& profile) {
  return profile.empty() ? std::string() : "profile:" + profile;
}

std::string ProfileOfTab(PrefService* prefs,
                         const std::string& space_id,
                         const std::string& favorite_id) {
  const std::vector<Space> spaces = LoadSpaces(prefs);
  if (!favorite_id.empty()) {
    for (const Favorite& favorite : LoadFavorites(prefs)) {
      if (favorite.id != favorite_id) {
        continue;
      }
      for (const Space& space : spaces) {
        if (favorite.space_id == space.id ||
            favorite.space_id == SharedFavoritesOf(space.profile)) {
          return space.profile;
        }
      }
      return std::string();
    }
  }
  auto it = std::ranges::find(spaces, space_id, &Space::id);
  return it != spaces.end() ? it->profile : std::string();
}

Space MakeNewSpace(const std::vector<Space>& existing) {
  std::vector<int> used;
  for (const Space& space : existing) {
    used.push_back(space.hue);
  }
  int hue = kNewSpaceHues[existing.size() % std::size(kNewSpaceHues)];
  for (int candidate : kNewSpaceHues) {
    if (!std::ranges::contains(used, candidate)) {
      hue = candidate;
      break;
    }
  }
  // With the profile's sign-ins, as every Space, until the user separates it
  // ("Connexions").
  return Make("Space " + base::NumberToString(existing.size() + 1), hue);
}

int CompanionHue(int hue) {
  // A neutral fades into the next darker one, black into graphite.
  if (hue >= kNeutralGray) {
    return hue == kNeutralGray ? kNeutralGraphite
           : hue == kNeutralGraphite ? kNeutralBlack
                                     : kNeutralGraphite;
  }
  hue = ((hue % 360) + 360) % 360;
  // Yellows to greens lean back to orange; the rest turn 45° on.
  if (hue >= 60 && hue < 140) {
    return hue - 35;
  }
  return (hue + 45) % 360;
}

// Bit 0: set; 1–5: the strength; 6–14: how far the end's hue is from the
// first; 15–19: its strength.
SpaceTint SpaceTint::For(int hue, int intensity, int theme) {
  // The three intensities (the design system's 10 % is the middle one).
  static constexpr std::array<int, 3> kStrengths = {3, 10, 17};
  SpaceTint tint;
  tint.hue = hue;
  const uint32_t bits = static_cast<uint32_t>(theme);
  if (bits & 1) {
    tint.strength = (bits >> 1) & 0x1F;
    tint.end_strength = (bits >> 15) & 0x1F;
  } else {
    tint.strength = tint.end_strength =
        kStrengths[std::clamp(intensity, kTintSoft, kTintVivid)];
  }
  tint.end_hue = bits & 1 && hue < kNeutralGray
                     ? (hue + static_cast<int>((bits >> 6) & 0x1FF)) % 360
                     : CompanionHue(hue);
  return tint;
}

int SpaceTint::theme() const {
  const int turn = ((end_hue - hue) % 360 + 360) % 360;
  return static_cast<int>(
      1u | static_cast<uint32_t>(std::clamp(strength, 0, kMaxStrength)) << 1 |
      static_cast<uint32_t>(turn) << 6 |
      static_cast<uint32_t>(std::clamp(end_strength, 0, kMaxStrength)) << 15);
}

int SpaceTint::intensity() const {
  return strength < 7 ? kTintSoft : strength < 14 ? kTintNormal : kTintVivid;
}

base::span<const TintPreset> TintPresets() {
  static constexpr TintPreset kPresets[] = {
      {u"Crépuscule", {295, 22, 5, 24}}, {u"Océan", {262, 22, 190, 18}},
      {u"Forêt", {165, 18, 112, 20}},    {u"Pêche", {52, 20, 5, 22}},
      {u"Bonbon", {340, 20, 285, 24}},
  };
  return kPresets;
}

SkColor AccentColor(int hue) {
  // OKLCH → OKLab → linear sRGB (Björn Ottosson's matrices).
  double kL = 0.62;
  double kC = 0.17;
  if (hue >= kNeutralGray) {
    kL = hue == kNeutralGray ? 0.62 : hue == kNeutralGraphite ? 0.45 : 0.3;
    kC = 0;
  }
  const double radians = hue * M_PI / 180;
  const double a = kC * std::cos(radians);
  const double b = kC * std::sin(radians);
  const double l = std::pow(kL + 0.3963377774 * a + 0.2158037573 * b, 3);
  const double m = std::pow(kL - 0.1055613458 * a - 0.0638541728 * b, 3);
  const double s = std::pow(kL - 0.0894841775 * a - 1.2914855480 * b, 3);
  return SkColorSetRGB(
      ToSrgbByte(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
      ToSrgbByte(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
      ToSrgbByte(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
}

}  // namespace bro::spaces
