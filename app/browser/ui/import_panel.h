#ifndef BRO_BROWSER_UI_IMPORT_PANEL_H_
#define BRO_BROWSER_UI_IMPORT_PANEL_H_

#include <stddef.h>

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "bro/browser/import/import_source.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/shell_dialogs/select_file_dialog.h"

namespace bro {

class ImportService;
class SpacesController;
struct ImportOutcome;

// What Réglages › Général › Importer shows: the browsers found on this Mac,
// then, for one of them, what to import, the progress, and what came in. The
// settings window draws its rows (bro_settings.cc), this decides them.
class ImportPanel : public ui::SelectFileDialog::Listener {
 public:
  // The settings window's own pieces.
  class Host {
   public:
    // Empties the panel.
    virtual void ClearImportPanel() = 0;
    // A new card, under `header` if any: the next rows go in it.
    virtual void AddImportCard(std::u16string header) = 0;
    virtual void AddImportRow(std::u16string title, std::u16string detail) = 0;
    // `main`: the card's main button, in the accent's color.
    virtual void AddImportButtonRow(std::u16string title,
                                    std::u16string detail,
                                    std::u16string button,
                                    bool main,
                                    base::RepeatingClosure pressed) = 0;
    virtual void AddImportSwitchRow(
        std::u16string title,
        std::u16string detail,
        bool on,
        base::RepeatingCallback<void(bool)> changed) = 0;
    // One of `choices`, in a menu.
    virtual void AddImportChoiceRow(
        std::u16string title,
        std::u16string detail,
        std::vector<std::u16string> choices,
        size_t selected,
        base::RepeatingCallback<void(size_t)> picked) = 0;
    // A line under the card.
    virtual void AddImportNote(std::u16string text) = 0;
    // The last of these changes was made.
    virtual void ImportPanelChanged() = 0;
    virtual gfx::NativeWindow ImportPanelWindow() = 0;

   protected:
    virtual ~Host() = default;
  };

  // `host` outlives it.
  ImportPanel(Host* host, base::WeakPtr<SpacesController> controller);
  ImportPanel(const ImportPanel&) = delete;
  ImportPanel& operator=(const ImportPanel&) = delete;
  ~ImportPanel() override;

 private:
  // Drawn again a moment later: what changes it is often one of its buttons,
  // which must not go while it is pressed.
  void ScheduleShow();
  void Show();
  void ShowSources();
  void ShowChoices();
  void ShowProgress();
  void ShowReport();
  void ShowOutcome(const std::string& source, const ImportOutcome& outcome);

  void FindSources();
  void Choose(size_t index);
  void ChooseFile();
  void SetWanted(importer::DataType type, bool on);
  void SetCookiesProfile(size_t index);
  void Import();
  void Back();
  void Open(const std::string& url);

  // ui::SelectFileDialog::Listener:
  void FileSelected(const ui::SelectedFileInfo& file, int index) override;
  void FileSelectionCanceled() override;

  // Null once its profile's windows are closed.
  ImportService* service();

  const raw_ptr<Host> host_;
  base::WeakPtr<SpacesController> controller_;
  bool searched_ = false;
  std::vector<importer::ImportSource> sources_;
  // The one whose content is being chosen.
  std::optional<importer::ImportSource> chosen_;
  std::set<importer::DataType> wanted_;
  // The extensions whose page was opened.
  std::set<std::string> opened_;
  bool show_scheduled_ = false;
  scoped_refptr<ui::SelectFileDialog> file_dialog_;
  base::CallbackListSubscription subscription_;
  base::WeakPtrFactory<ImportPanel> weak_factory_{this};
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_IMPORT_PANEL_H_
