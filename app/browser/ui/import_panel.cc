#include "bro/browser/ui/import_panel.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/number_formatting.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "bro/browser/import/chromium_data.h"
#include "bro/browser/spaces/browser_import.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/import_service.h"
#include "bro/browser/ui/spaces_controller.h"
#include "build/build_config.h"
#include "ui/shell_dialogs/select_file_policy.h"
#include "ui/shell_dialogs/selected_file_info.h"
#include "url/gurl.h"

namespace bro {

using importer::DataType;
using importer::ImportSource;
using importer::SourceKind;

namespace {

std::u16string Number(size_t number) {
  return base::FormatNumber(static_cast<int64_t>(number));
}

// "Historique".
std::u16string TitleOf(DataType type) {
  switch (type) {
    case DataType::kSpaces:
      return Tr(u"Spaces, sites épinglés et favoris");
    case DataType::kBookmarks:
      return Tr(u"Favoris");
    case DataType::kArchive:
      return Tr(u"Onglets archivés");
    case DataType::kHistory:
      return Tr(u"Historique");
    case DataType::kPasswords:
      return Tr(u"Mots de passe");
    case DataType::kCookies:
      return Tr(u"Connexions aux sites");
    case DataType::kExtensions:
      return Tr(u"Extensions");
    case DataType::kSearchEngines:
      return Tr(u"Raccourcis de recherche");
  }
}

// What importing it does, where the title does not say it.
std::u16string ExplanationOf(DataType type) {
  switch (type) {
    case DataType::kSpaces:
      return Tr(u"Un Space du même nom dans Bro reçoit les sites en plus.");
    case DataType::kBookmarks:
      return Tr(u"Dans un dossier du Space affiché.");
    case DataType::kArchive:
      return Tr(u"Ceux des 30 derniers jours.");
    case DataType::kHistory:
      return Tr(u"Les 90 derniers jours.");
    case DataType::kPasswords:
      return Tr(u"Ceux que Bro a déjà ne changent pas.");
    case DataType::kCookies:
      return Tr(u"Pour rester connecté à vos sites. Ceux où Bro est déjà allé "
                u"ne changent pas.");
    case DataType::kExtensions:
      return Tr(u"Bro en fait la liste : vous choisissez lesquelles "
                u"installer.");
    case DataType::kSearchEngines:
      return Tr(u"Ceux que vous avez créés, comme « w chats » pour chercher "
                u"dans Wikipédia. Le moteur de recherche de Bro ne change "
                u"pas.");
  }
}

// "86 mots de passe", with "1 mot de passe" for one.
std::u16string AddedText(const ImportOutcome& outcome) {
  const std::u16string count = Number(outcome.added);
  const bool one = outcome.added == 1;
  switch (outcome.type) {
    case DataType::kSpaces:
      return Tr(u"Spaces : $1 · Sites épinglés : $2 · Favoris : $3",
                {count, Number(outcome.pinned), Number(outcome.favorites)});
    case DataType::kBookmarks:
      return one ? Tr(u"1 favori importé")
                 : Tr(u"$1 favoris importés", {count});
    case DataType::kArchive:
      return one ? Tr(u"1 onglet archivé importé")
                 : Tr(u"$1 onglets archivés importés", {count});
    case DataType::kHistory:
      return one ? Tr(u"1 visite importée")
                 : Tr(u"$1 visites importées", {count});
    case DataType::kPasswords:
      return one ? Tr(u"1 mot de passe importé")
                 : Tr(u"$1 mots de passe importés", {count});
    case DataType::kCookies:
      return one ? Tr(u"Connexions de 1 site importées")
                 : Tr(u"Connexions de $1 sites importées", {count});
    case DataType::kExtensions:
      return one ? Tr(u"1 extension à installer, si vous le voulez")
                 : Tr(u"$1 extensions à installer, si vous le voulez",
                      {count});
    case DataType::kSearchEngines:
      return one ? Tr(u"1 raccourci de recherche importé")
                 : Tr(u"$1 raccourcis de recherche importés", {count});
  }
}

// What stayed in the other browser, and why: "", or after what came in.
std::u16string LeftText(const ImportOutcome& outcome) {
  std::u16string text;
  if (outcome.not_sites > 0) {
    text += u" · " + (outcome.not_sites == 1
                          ? Tr(u"1 laissé : il n’est pas pour un site web")
                          : Tr(u"$1 laissés : ils ne sont pas pour un site web",
                               {Number(outcome.not_sites)}));
  }
  if (outcome.undecrypted > 0) {
    const bool one = outcome.undecrypted == 1;
    const std::vector<std::u16string> count = {Number(outcome.undecrypted)};
    if (outcome.type == DataType::kCookies) {
      text += u" · " + (one ? Tr(u"1 site que Bro n’a pas pu déchiffrer")
                            : Tr(u"$1 sites que Bro n’a pas pu déchiffrer",
                                 count));
    } else {
      text += u" · " + (one ? Tr(u"1 que Bro n’a pas pu déchiffrer")
                            : Tr(u"$1 que Bro n’a pas pu déchiffrer", count));
    }
  }
  if (outcome.ignored > 0) {
    text += u" · " + (outcome.ignored == 1
                          ? Tr(u"1 ignoré")
                          : Tr(u"$1 ignorés", {Number(outcome.ignored)}));
  }
  if (outcome.partitioned) {
    text += u" · " + Tr(u"Sans les connexions d’un site affiché dans un autre "
                        u"(une vidéo, un bouton de partage)");
  }
  if (outcome.containers) {
    text += u" · " + Tr(u"Sans celles des onglets conteneurs");
  }
  return text;
}

}  // namespace

ImportPanel::ImportPanel(Host* host, base::WeakPtr<SpacesController> controller)
    : host_(host), controller_(std::move(controller)) {
  if (ImportService* service = this->service()) {
    subscription_ = service->AddListener(base::BindRepeating(
        &ImportPanel::ScheduleShow, base::Unretained(this)));
  }
  Show();
  FindSources();
}

ImportPanel::~ImportPanel() {
  if (file_dialog_) {
    file_dialog_->ListenerDestroyed();
  }
}

ImportService* ImportPanel::service() {
  return controller_ ? ImportService::Get(controller_->profile()) : nullptr;
}

void ImportPanel::ScheduleShow() {
  if (show_scheduled_) {
    return;
  }
  show_scheduled_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&ImportPanel::Show, weak_factory_.GetWeakPtr()));
}

void ImportPanel::Show() {
  show_scheduled_ = false;
  host_->ClearImportPanel();
  ImportService* service = this->service();
  if (service && service->progress()) {
    ShowProgress();
  } else if (service && service->report()) {
    ShowReport();
  } else if (chosen_) {
    ShowChoices();
  } else {
    ShowSources();
  }
  host_->ImportPanelChanged();
}

void ImportPanel::ShowSources() {
  host_->AddImportCard(Tr(u"Depuis un autre navigateur"));
  if (sources_.empty()) {
    host_->AddImportRow(
        searched_ ? Tr(u"Aucun autre navigateur trouvé sur ce Mac.")
                  : Tr(u"Recherche des navigateurs…"),
        u"");
  }
  for (size_t i = 0; i < sources_.size(); ++i) {
    std::u16string detail;
    for (DataType type : importer::TypesOf(sources_[i])) {
      detail += (detail.empty() ? u"" : u" · ") + TitleOf(type);
    }
    host_->AddImportButtonRow(
        base::UTF8ToUTF16(sources_[i].name), std::move(detail),
        Tr(u"Importer…"), /*main=*/true,
        base::BindRepeating(&ImportPanel::Choose, base::Unretained(this), i));
  }
  host_->AddImportCard(std::u16string());
  host_->AddImportButtonRow(
      Tr(u"Depuis un fichier"),
      Tr(u"Les données exportées par Safari (.zip), des mots de passe (.csv) "
         u"ou des favoris (.html). Bro garde les mots de passe chiffrés, avec "
         u"une clé rangée dans le Trousseau de votre Mac."),
      Tr(u"Choisir…"), /*main=*/true,
      base::BindRepeating(&ImportPanel::ChooseFile, base::Unretained(this)));
}

void ImportPanel::ShowChoices() {
  const std::u16string name = base::UTF8ToUTF16(chosen_->name);
  host_->AddImportCard(Tr(u"Importer depuis $1", {name}));
  for (DataType type : importer::TypesOf(*chosen_)) {
    host_->AddImportSwitchRow(
        TitleOf(type), ExplanationOf(type), wanted_.contains(type),
        base::BindRepeating(&ImportPanel::SetWanted, base::Unretained(this),
                            type));
    if (type == DataType::kSpaces && chosen_->profile_names.size() > 1 &&
        wanted_.contains(type)) {
      host_->AddImportNote(
          Tr(u"Les profils de $1 viennent avec leurs Spaces : chacun garde ses "
             u"connexions, son historique et ses mots de passe.",
             {name}));
    }
    // Without its Spaces, all goes to one profile.
    if (type == DataType::kCookies && chosen_->profile_names.size() > 1 &&
        !wanted_.contains(DataType::kSpaces)) {
      std::vector<std::u16string> names;
      for (const std::string& profile : chosen_->profile_names) {
        names.push_back(base::UTF8ToUTF16(profile));
      }
      host_->AddImportChoiceRow(
          Tr(u"Profil des connexions"),
          Tr(u"Dans $1, chaque profil a ses connexions. Sans ses Spaces, Bro "
             u"reprend celles d’un seul profil.",
             {name}),
          std::move(names), chosen_->cookies_profile,
          base::BindRepeating(&ImportPanel::SetCookiesProfile,
                              base::Unretained(this)));
    }
  }
  if (!chosen_->keychain_service.empty()) {
    host_->AddImportNote(
        Tr(u"Pour les mots de passe et les connexions, macOS vous demandera "
           u"si Bro peut lire la clé de $1 dans votre Trousseau. Elle ne sert "
           u"que le temps de l’importation. Si vous refusez, le reste est "
           u"importé quand même.",
           {name}));
  } else if (chosen_->kind == SourceKind::kFirefox ||
             chosen_->kind == SourceKind::kZen) {
    host_->AddImportNote(
        Tr(u"Si vous avez choisi un mot de passe principal dans $1, Bro ne le "
           u"demande pas : il vous dira comment reprendre vos mots de passe "
           u"par un fichier.",
           {name}));
  } else if (chosen_->kind == SourceKind::kSafari) {
    host_->AddImportNote(
        Tr(u"macOS protège les données de Safari. Autorisez Bro dans Réglages "
           u"Système › Confidentialité et sécurité › Accès complet au "
           u"disque, ou bien, dans Safari, choisissez Fichier › Exporter les "
           u"données de navigation, puis donnez ce fichier à Bro avec "
           u"« Depuis un fichier »."));
  }
  host_->AddImportCard(std::u16string());
  host_->AddImportButtonRow(
      Tr(u"Commencer l’importation"),
      Tr(u"Vous pouvez la refaire plus tard : rien n’arrive en double."),
      Tr(u"Importer"), /*main=*/true,
      base::BindRepeating(&ImportPanel::Import, base::Unretained(this)));
  host_->AddImportButtonRow(
      Tr(u"Revenir à la liste"), u"", Tr(u"Retour"), /*main=*/false,
      base::BindRepeating(&ImportPanel::Back, base::Unretained(this)));
}

void ImportPanel::ShowProgress() {
  const ImportProgress& progress = *service()->progress();
  host_->AddImportCard(
      Tr(u"Importer depuis $1", {base::UTF8ToUTF16(progress.source)}));
  std::u16string detail = Tr(u"Importation…");
  if (progress.asking_key) {
    detail = Tr(u"Répondez à la fenêtre de macOS.");
  } else if (progress.total > 0) {
    detail = Tr(u"$1 sur $2", {Number(progress.done), Number(progress.total)});
  }
  host_->AddImportRow(TitleOf(progress.type), std::move(detail));
  // What is done already.
  if (const std::optional<ImportReport>& report = service()->report()) {
    for (const ImportOutcome& outcome : report->outcomes) {
      ShowOutcome(report->source, outcome);
    }
  }
}

void ImportPanel::ShowReport() {
  const ImportReport& report = *service()->report();
  const std::u16string name = base::UTF8ToUTF16(report.source);
  host_->AddImportCard(Tr(u"Importé depuis $1", {name}));
  bool denied = false;
  for (const ImportOutcome& outcome : report.outcomes) {
    ShowOutcome(report.source, outcome);
    denied |= outcome.status == ImportOutcome::Status::kDenied;
  }
  if (report.outcomes.empty()) {
    host_->AddImportRow(
        Tr(u"Bro n’a rien trouvé à importer dans ce fichier."), u"");
  }
  if (denied) {
    host_->AddImportButtonRow(
        Tr(u"macOS protège les données de Safari."),
        Tr(u"Autorisez Bro dans Accès complet au disque, puis importez à "
           u"nouveau. Vous pourrez retirer cette autorisation ensuite."),
        Tr(u"Ouvrir les Réglages…"), /*main=*/true,
        base::BindRepeating([] {
#if BUILDFLAG(IS_MAC)
          spaces::OpenFullDiskAccessSettings();
#endif
        }));
  }
  if (!report.extensions.empty()) {
    host_->AddImportCard(Tr(u"Extensions de $1", {name}));
    for (const importer::ImportableExtension& extension : report.extensions) {
      host_->AddImportButtonRow(
          base::UTF8ToUTF16(extension.name),
          opened_.contains(extension.id)
              ? Tr(u"Sa page est ouverte dans Bro.")
              : std::u16string(),
          Tr(u"Voir…"), /*main=*/false,
          base::BindRepeating(
              [](ImportPanel* self, const std::string& id) {
                self->opened_.insert(id);
                self->Open(importer::WebStoreUrl(id));
                self->ScheduleShow();
              },
              base::Unretained(this), extension.id));
    }
    host_->AddImportNote(
        Tr(u"« Voir… » ouvre la page de l’extension dans le Chrome Web Store, "
           u"où vous l’installez. Certaines n’existent plus, ou demandent de "
           u"vous connecter à nouveau."));
  }
  host_->AddImportCard(std::u16string());
  host_->AddImportButtonRow(
      Tr(u"Importer autre chose"), u"", Tr(u"Retour"), /*main=*/false,
      base::BindRepeating(&ImportPanel::Back, base::Unretained(this)));
}

void ImportPanel::ShowOutcome(const std::string& source,
                              const ImportOutcome& outcome) {
  std::u16string detail;
  switch (outcome.status) {
    case ImportOutcome::Status::kDone: {
      const bool none =
          outcome.added + outcome.pinned + outcome.favorites == 0;
      detail = none ? Tr(u"Rien de nouveau") : AddedText(outcome);
      if (outcome.already > 0) {
        detail += u" · " +
                  Tr(u"$1 déjà dans Bro", {Number(outcome.already)});
      }
      detail += LeftText(outcome);
      break;
    }
    case ImportOutcome::Status::kNothing:
      detail = Tr(u"Rien à importer");
      break;
    case ImportOutcome::Status::kDenied:
      detail = Tr(u"macOS n’a pas laissé Bro les lire.");
      break;
    case ImportOutcome::Status::kKeyRefused:
      detail = Tr(u"Pas importés : vous n’avez pas laissé Bro lire la clé de "
                  u"$1.",
                  {base::UTF8ToUTF16(source)});
      break;
    case ImportOutcome::Status::kUnreadable:
      detail = Tr(u"Bro n’a pas réussi à les lire.");
      break;
    case ImportOutcome::Status::kPrimaryPassword:
      detail = Tr(u"Pas importés : $1 les protège par un mot de passe "
                  u"principal, que Bro ne demande pas. Dans $1, ouvrez "
                  u"about:logins, exportez les mots de passe dans un fichier, "
                  u"puis donnez ce fichier à Bro avec « Depuis un fichier ». "
                  u"Effacez-le ensuite.",
                  {base::UTF8ToUTF16(source)});
      break;
  }
  host_->AddImportRow(TitleOf(outcome.type), std::move(detail));
}

void ImportPanel::FindSources() {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&importer::DetectImportSources),
      base::BindOnce(
          [](base::WeakPtr<ImportPanel> self,
             std::vector<ImportSource> sources) {
            if (self) {
              self->searched_ = true;
              self->sources_ = std::move(sources);
              self->ScheduleShow();
            }
          },
          weak_factory_.GetWeakPtr()));
}

void ImportPanel::Choose(size_t index) {
  if (index >= sources_.size()) {
    return;
  }
  chosen_ = sources_[index];
  const std::vector<DataType> types = importer::TypesOf(*chosen_);
  wanted_ = std::set<DataType>(types.begin(), types.end());
  ScheduleShow();
}

void ImportPanel::SetWanted(DataType type, bool on) {
  if (on) {
    wanted_.insert(type);
  } else {
    wanted_.erase(type);
  }
  // What is said of its profiles changes with its Spaces.
  if (type == DataType::kSpaces && chosen_ &&
      chosen_->profile_names.size() > 1) {
    ScheduleShow();
  }
}

void ImportPanel::SetCookiesProfile(size_t index) {
  if (chosen_ && index < chosen_->profiles.size()) {
    chosen_->cookies_profile = index;
  }
}

void ImportPanel::Import() {
  ImportService* service = this->service();
  if (!service || !chosen_ || wanted_.empty()) {
    return;
  }
  ImportSource source = *std::move(chosen_);
  chosen_.reset();
  opened_.clear();
  service->Start(controller_, std::move(source),
                 std::vector<DataType>(wanted_.begin(), wanted_.end()));
  ScheduleShow();
}

void ImportPanel::Back() {
  chosen_.reset();
  if (ImportService* service = this->service()) {
    service->ClearReport();
  }
  ScheduleShow();
}

void ImportPanel::Open(const std::string& url) {
  if (controller_) {
    controller_->OpenInNewTab(GURL(url));
  }
}

// MARK: A file.

void ImportPanel::ChooseFile() {
  if (file_dialog_ || !service() || service()->progress()) {
    return;
  }
  file_dialog_ = ui::SelectFileDialog::Create(this, /*policy=*/nullptr);
  ui::SelectFileDialog::FileTypeInfo types;
  types.extensions = {{"zip", "csv", "html", "htm", "json"}};
  file_dialog_->SelectFile(
      ui::SelectFileDialog::SELECT_OPEN_FILE, Tr(u"Choisir un fichier"),
      base::FilePath(), &types, /*file_type_index=*/1,
      base::FilePath::StringType(), host_->ImportPanelWindow());
}

void ImportPanel::FileSelected(const ui::SelectedFileInfo& file, int index) {
  file_dialog_.reset();
  ImportService* service = this->service();
  if (!service) {
    return;
  }
  ImportSource source;
  source.kind = SourceKind::kFile;
  source.name = file.file_path.BaseName().RemoveExtension().value();
  source.profiles = {file.local_path.empty() ? file.file_path
                                             : file.local_path};
  opened_.clear();
  std::vector<DataType> types = importer::TypesOf(source);
  service->Start(controller_, std::move(source), std::move(types));
  ScheduleShow();
}

void ImportPanel::FileSelectionCanceled() {
  file_dialog_.reset();
}

}  // namespace bro
