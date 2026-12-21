#include "bro/browser/spaces/favorites.h"

#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "base/values.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace bro::spaces {

void RegisterFavoritesPrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kFavoritesPref);
  registry->RegisterBooleanPref(kFavoritesPerSpacePref, false);
}

namespace {

constexpr char kNormal[] = "n";
constexpr char kWide[] = "w";
constexpr char kBig[] = "xl";

}  // namespace

std::vector<Favorite> LoadFavorites(PrefService* prefs) {
  std::vector<Favorite> favorites;
  bool sized = false;
  for (const base::Value& item : prefs->GetList(kFavoritesPref)) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* id = dict ? dict->FindString("id") : nullptr;
    const std::string* url = dict ? dict->FindString("url") : nullptr;
    if (!id || !url) {
      continue;
    }
    const std::string* title = dict->FindString("title");
    const std::string* size = dict->FindString("size");
    const std::string* space = dict->FindString("space");
    sized |= size != nullptr;
    favorites.push_back(
        {*id, title ? *title : *url, *url,
         !size              ? TileSize::kNormal
         : *size == kWide   ? TileSize::kWide
         : *size == kBig    ? TileSize::kBig
                            : TileSize::kNormal,
         space ? *space : std::string()});
  }
  // Before sizes were stored, the first favorite was the large tile.
  if (!sized && !favorites.empty()) {
    favorites.front().size = TileSize::kBig;
  }
  return favorites;
}

void SaveFavorites(PrefService* prefs, const std::vector<Favorite>& favorites) {
  ScopedListPrefUpdate update(prefs, kFavoritesPref);
  update->clear();
  for (const Favorite& favorite : favorites) {
    base::DictValue dict;
    if (!favorite.space_id.empty()) {
      dict.Set("space", favorite.space_id);
    }
    update->Append(std::move(dict)
                       .Set("id", favorite.id)
                       .Set("title", favorite.title)
                       .Set("url", favorite.url)
                       .Set("size", favorite.size == TileSize::kWide  ? kWide
                                    : favorite.size == TileSize::kBig ? kBig
                                                                      : kNormal));
  }
}

Favorite MakeFavorite(std::string title, std::string url) {
  return {base::Uuid::GenerateRandomV4().AsLowercaseString(), std::move(title),
          std::move(url)};
}

std::map<std::string, std::string> RemoveDuplicateFavorites(
    std::vector<Favorite>& favorites) {
  std::map<std::string, std::string> kept;
  std::map<std::string, std::string> removed;
  std::erase_if(favorites, [&](const Favorite& favorite) {
    std::string url = base::ToLowerASCII(
        base::TrimWhitespaceASCII(favorite.url, base::TRIM_ALL));
    while (url.ends_with('/')) {
      url.pop_back();
    }
    auto [it, added] =
        kept.emplace(favorite.space_id + "|" + url, favorite.id);
    if (!added) {
      removed[favorite.id] = it->second;
    }
    return !added;
  });
  return removed;
}

}  // namespace bro::spaces
