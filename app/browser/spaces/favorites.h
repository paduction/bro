#ifndef BRO_BROWSER_SPACES_FAVORITES_H_
#define BRO_BROWSER_SPACES_FAVORITES_H_

#include <map>
#include <string>
#include <vector>

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}

namespace bro::spaces {

// List of {id, title, url, size, space} dictionaries, in display order.
// Favorites are shared by the Spaces (the grid at the top of the sidebar
// does not change when switching between them), except for a Space with its
// own (Space::own_favorites; `space`: its id). Both lists are kept: a Space
// going back to its own finds them as they were.
inline constexpr char kFavoritesPref[] = "bro.favorites";
// Before each Space chose (until 2026-11-03), one option for all: every
// Space with its own. Read once, into Space::own_favorites.
inline constexpr char kFavoritesPerSpacePref[] = "bro.favorites_per_space";

// A favorite's tile in the 4-column grid (the mockup's "Taille normale",
// "Large · 2 × 1", "Grande · 2 × 2").
enum class TileSize { kNormal, kWide, kBig };

struct Favorite {
  std::string id;
  std::string title;
  std::string url;
  TileSize size = TileSize::kNormal;
  // The Space it belongs to, or empty: shared by every Space.
  std::string space_id;
};

void RegisterFavoritesPrefs(user_prefs::PrefRegistrySyncable* registry);
std::vector<Favorite> LoadFavorites(PrefService* prefs);
void SaveFavorites(PrefService* prefs, const std::vector<Favorite>& favorites);
Favorite MakeFavorite(std::string title, std::string url);
// Two tiles of one site in one place (the same Space, or both shared; the
// address compared as the sync's first join does: case and trailing "/"
// aside) are a duplicate: the first one stays. Returns each removed id with
// the id kept in its place (its open tabs join that one).
std::map<std::string, std::string> RemoveDuplicateFavorites(
    std::vector<Favorite>& favorites);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_FAVORITES_H_
