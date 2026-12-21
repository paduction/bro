#ifndef BRO_BROWSER_UI_DOWNLOAD_NAMES_H_
#define BRO_BROWSER_UI_DOWNLOAD_NAMES_H_

#include <string_view>

class PrefService;

namespace download {
class DownloadItem;
}

namespace bro {

// "Donner un nom clair aux téléchargements" (Réglages de Bro › Intelligence,
// off at first; spaces::kAiFileNamesPref): a document that just arrived with a
// name that says nothing ("document(3).pdf", "scan_20261201_0007.pdf") gets
// one from Apple's on-device model (apple_ai.h), from the file's text, its
// page and its name. Its extension stays; nothing leaves the Mac.

// Whether a file's name, without its extension, says nothing of it: no word
// but the usual ones ("document", "scan"…), dates, numbers, ids.
bool IsUnclearFileName(std::string_view name);

// Once for each download, when it completes.
void MaybeNameDownload(const PrefService* prefs, download::DownloadItem* item);

}  // namespace bro

#endif  // BRO_BROWSER_UI_DOWNLOAD_NAMES_H_
