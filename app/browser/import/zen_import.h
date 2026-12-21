#ifndef BRO_BROWSER_IMPORT_ZEN_IMPORT_H_
#define BRO_BROWSER_IMPORT_ZEN_IMPORT_H_

#include <optional>
#include <string_view>

#include "base/files/file_path.h"
#include "bro/browser/spaces/arc_import.h"

namespace bro::importer {

// Zen's Spaces with their pinned tabs in their folders, and its "Essentials"
// as favorites: from zen-sessions.jsonlz4, else Firefox's session, else the
// tables older versions added to places.sqlite. Not its open tabs. nullopt:
// none, or not readable.
std::optional<spaces::ArcImport> ParseZenSession(std::string_view json);

// From a profile. Blocking.
std::optional<spaces::ArcImport> ReadZenSpaces(const base::FilePath& profile);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_ZEN_IMPORT_H_
