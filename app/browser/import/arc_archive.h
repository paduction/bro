#ifndef BRO_BROWSER_IMPORT_ARC_ARCHIVE_H_
#define BRO_BROWSER_IMPORT_ARC_ARCHIVE_H_

#include <optional>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "bro/browser/spaces/archive.h"

namespace bro::importer {

// ~/Library/Application Support/Arc/StorableArchiveItems.json.
base::FilePath ArcArchivePath();

// The tabs Arc archived, the most recent first; `space_id` is the one of
// their Space in Arc (spaces::ArcImport::source_ids). nullopt: not Arc's
// archive.
std::optional<std::vector<spaces::ArchivedTab>> ParseArcArchive(
    std::string_view json);

}  // namespace bro::importer

#endif  // BRO_BROWSER_IMPORT_ARC_ARCHIVE_H_
