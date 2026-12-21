#include "bro/browser/spaces/archive.h"

#include <algorithm>
#include <functional>
#include <set>
#include <utility>

#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "bro/browser/ui/bro_strings.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace bro::spaces {

namespace {

base::DictValue ToValue(const ArchivedTab& tab) {
  return base::DictValue()
      .Set("url", tab.url)
      .Set("title", tab.title)
      .Set("space", tab.space_id)
      .Set("archived", tab.archived.InSecondsFSinceUnixEpoch());
}

}  // namespace

std::u16string ArchiveAfterLabel(int hours) {
  if (hours <= 0) {
    return Tr(u"jamais");
  }
  if (hours % 24 == 0 && hours > 24) {
    return Tr(u"$1 jours", {base::NumberToString16(hours / 24)});
  }
  return Tr(hours > 1 ? u"$1 heures" : u"$1 heure",
            {base::NumberToString16(hours)});
}

void RegisterArchivePrefs(user_prefs::PrefRegistrySyncable* registry) {
  registry->RegisterListPref(kArchivePref);
  registry->RegisterIntegerPref(kArchiveAfterHoursPref,
                                kDefaultArchiveAfterHours);
}

std::vector<ArchivedTab> LoadArchive(PrefService* prefs) {
  std::vector<ArchivedTab> tabs;
  for (const base::Value& item : prefs->GetList(kArchivePref)) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* url = dict ? dict->FindString("url") : nullptr;
    const std::optional<double> archived =
        dict ? dict->FindDouble("archived") : std::nullopt;
    if (!url || !archived) {
      continue;
    }
    const std::string* title = dict->FindString("title");
    const std::string* space = dict->FindString("space");
    tabs.push_back({*url, title ? *title : *url, space ? *space : "",
                    base::Time::FromSecondsSinceUnixEpoch(*archived)});
  }
  return tabs;
}

void AddToArchive(PrefService* prefs, const std::vector<ArchivedTab>& tabs) {
  std::vector<ArchivedTab> all = tabs;
  for (ArchivedTab& tab : LoadArchive(prefs)) {
    all.push_back(std::move(tab));
  }
  const base::Time oldest = base::Time::Now() - kArchiveKeep;
  ScopedListPrefUpdate update(prefs, kArchivePref);
  update->clear();
  for (const ArchivedTab& tab : all) {
    if (tab.archived < oldest || update->size() >= kArchiveMaxEntries) {
      continue;
    }
    update->Append(ToValue(tab));
  }
}

size_t MergeIntoArchive(PrefService* prefs,
                        const std::vector<ArchivedTab>& tabs,
                        size_t* already) {
  auto key = [](const ArchivedTab& tab) {
    return std::make_pair(
        tab.url, static_cast<int64_t>(tab.archived.InSecondsFSinceUnixEpoch()));
  };
  *already = 0;
  std::vector<ArchivedTab> all = LoadArchive(prefs);
  std::set<std::pair<std::string, int64_t>> known;
  for (const ArchivedTab& tab : all) {
    known.insert(key(tab));
  }
  const base::Time oldest = base::Time::Now() - kArchiveKeep;
  std::set<std::pair<std::string, int64_t>> added;
  for (const ArchivedTab& tab : tabs) {
    if (tab.archived < oldest) {
      continue;
    }
    if (!known.insert(key(tab)).second) {
      ++*already;
      continue;
    }
    added.insert(key(tab));
    all.push_back(tab);
  }
  if (added.empty()) {
    return 0;
  }
  // Most recent first: the ones beyond the limit are the oldest.
  std::ranges::stable_sort(all, std::ranges::greater(),
                           &ArchivedTab::archived);
  if (all.size() > kArchiveMaxEntries) {
    all.resize(kArchiveMaxEntries);
  }
  base::ListValue list;
  size_t count = 0;
  for (const ArchivedTab& tab : all) {
    count += added.contains(key(tab));
    list.Append(ToValue(tab));
  }
  prefs->SetList(kArchivePref, std::move(list));
  return count;
}

void RemoveFromArchive(PrefService* prefs,
                       const std::string& url,
                       base::Time archived) {
  ScopedListPrefUpdate update(prefs, kArchivePref);
  update->EraseIf([&](const base::Value& item) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* item_url = dict ? dict->FindString("url") : nullptr;
    const std::optional<double> item_archived =
        dict ? dict->FindDouble("archived") : std::nullopt;
    return item_url && *item_url == url && item_archived &&
           *item_archived == archived.InSecondsFSinceUnixEpoch();
  });
}

void ClearArchive(PrefService* prefs, const std::string& space_id) {
  ScopedListPrefUpdate update(prefs, kArchivePref);
  update->EraseIf([&](const base::Value& item) {
    const base::DictValue* dict = item.GetIfDict();
    const std::string* space = dict ? dict->FindString("space") : nullptr;
    return space && *space == space_id;
  });
}

}  // namespace bro::spaces
