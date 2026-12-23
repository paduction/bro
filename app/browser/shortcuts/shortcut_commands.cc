#include "bro/browser/shortcuts/shortcut_commands.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "bro/browser/ui/bro_strings.h"
#include "chrome/app/chrome_command_ids.h"

namespace bro::shortcuts {

namespace {

enum Flag : int {
  kNone = 0,
  kInMenu = 1 << 0,
  kUnlisted = 1 << 1,
  kNotWhileTyping = 1 << 2,
};

struct Entry {
  int id;
  std::string_view name;
  Group group;
  std::u16string_view title;
  // Separated by spaces; "#" is the command's number, in a series.
  std::string_view defaults;
  int flags = kNone;
  // A series of `count` commands, "name-1" to "name-9".
  int count = 1;
};

// The defaults are the ones of Chromium's menus (accelerators_cocoa.mm,
// main_menu_builder.mm) and of its hidden table
// (global_keyboard_shortcuts_mac.mm): change one, change the other.
constexpr Entry kEntries[] = {
    // Onglets.
    {IDC_NEW_TAB, "new-tab", Group::kTabs, u"Nouvel onglet", "cmd+t", kInMenu},
    {IDC_CLOSE_TAB, "close-tab", Group::kTabs, u"Fermer l’onglet", "cmd+w",
     kInMenu},
    {IDC_RESTORE_TAB, "restore-tab", Group::kTabs,
     u"Rouvrir le dernier onglet fermé", "shift+cmd+t", kInMenu},
    {IDC_BOOKMARK_THIS_TAB, "pin-tab", Group::kTabs, u"Épingler l’onglet",
     "cmd+d", kInMenu},
    {IDC_DUPLICATE_TAB, "duplicate-tab", Group::kTabs, u"Dupliquer l’onglet",
     "", kInMenu},
    {IDC_WINDOW_MUTE_SITE, "mute-site", Group::kTabs, u"Couper le son du site",
     "", kInMenu},
    {IDC_SELECT_NEXT_TAB, "next-tab", Group::kTabs, u"Onglet suivant",
     "shift+cmd+] ctrl+pagedown alt+cmd+right"},
    {IDC_SELECT_PREVIOUS_TAB, "previous-tab", Group::kTabs,
     u"Onglet précédent", "shift+cmd+[ ctrl+pageup alt+cmd+left"},
    {IDC_CYCLE_TO_NEXT_TAB, "cycle-next-tab", Group::kTabs,
     u"Passer d’un onglet à l’autre", "ctrl+tab", kInMenu},
    {IDC_CYCLE_TO_PREV_TAB, "cycle-previous-tab", Group::kTabs,
     u"Passer d’un onglet à l’autre, en arrière", "ctrl+shift+tab", kInMenu},
    {IDC_SELECT_TAB_0, "tab", Group::kTabs, u"Aller à l’onglet $1", "cmd+#",
     kNone, 8},
    {IDC_SELECT_LAST_TAB, "last-tab", Group::kTabs, u"Aller au dernier onglet",
     "cmd+9"},
    {IDC_MOVE_TAB_NEXT, "move-tab-down", Group::kTabs,
     u"Descendre l’onglet dans la liste", "ctrl+shift+pagedown"},
    {IDC_MOVE_TAB_PREVIOUS, "move-tab-up", Group::kTabs,
     u"Monter l’onglet dans la liste", "ctrl+shift+pageup"},
    {IDC_TAB_SEARCH, "search-tabs", Group::kTabs, u"Rechercher un onglet",
     "shift+cmd+a", kInMenu},
    {IDC_BRO_TOGGLE_SPLIT, "split", Group::kTabs,
     u"Deux pages côte à côte, ou une seule", "alt+cmd+s"},
    {IDC_BRO_CLEAN_TODAY, "clean-today", Group::kTabs,
     u"Nettoyer les onglets du jour", "shift+cmd+k"},
    {IDC_BRO_SLEEP_BACKGROUND_TABS, "sleep-tabs", Group::kTabs,
     u"Geler les onglets inactifs", "alt+cmd+g"},
    {IDC_BRO_MOVE_TO_NEW_WINDOW, "move-to-new-window", Group::kTabs,
     u"Déplacer l’onglet vers une nouvelle fenêtre", "alt+shift+cmd+n"},
    // Chromium's tab groups, which the sidebar doesn't show.
    {IDC_CREATE_NEW_TAB_GROUP, "group-create", Group::kTabs,
     u"Créer un groupe d’onglets", "ctrl+cmd+p", kUnlisted},
    {IDC_ADD_NEW_TAB_TO_GROUP, "group-add", Group::kTabs,
     u"Nouvel onglet dans le groupe", "ctrl+cmd+c", kUnlisted},
    {IDC_CLOSE_TAB_GROUP, "group-close", Group::kTabs,
     u"Fermer le groupe d’onglets", "ctrl+cmd+w", kUnlisted},
    {IDC_FOCUS_NEXT_TAB_GROUP, "group-next", Group::kTabs,
     u"Groupe d’onglets suivant", "ctrl+cmd+x", kUnlisted},
    {IDC_FOCUS_PREV_TAB_GROUP, "group-previous", Group::kTabs,
     u"Groupe d’onglets précédent", "ctrl+cmd+z", kUnlisted},
    // ⌥⌘N in its menu too, where Little Bro's comes first: none of its own.
    {IDC_NEW_SPLIT_TAB, "new-split-tab", Group::kTabs,
     u"Ajouter l’onglet à un nouveau split", "", kInMenu | kUnlisted},

    // Spaces. ⌃1 to ⌃9, as Arc's.
    {IDC_BRO_SPACE_1, "space", Group::kSpaces, u"Aller au Space $1", "ctrl+#",
     kNone, 9},
    {IDC_BRO_NEXT_SPACE, "next-space", Group::kSpaces, u"Space suivant", ""},
    {IDC_BRO_PREVIOUS_SPACE, "previous-space", Group::kSpaces,
     u"Space précédent", ""},
    {IDC_BRO_NEW_SPACE, "new-space", Group::kSpaces, u"Nouveau Space",
     "ctrl+cmd+n"},

    // Page.
    {IDC_FOCUS_LOCATION, "address", Group::kPage, u"Modifier l’adresse",
     "cmd+l", kInMenu},
    {IDC_BACK, "back", Group::kPage, u"Page précédente", "cmd+[ cmd+left",
     kInMenu},
    {IDC_FORWARD, "forward", Group::kPage, u"Page suivante",
     "cmd+] cmd+right", kInMenu},
    {IDC_RELOAD, "reload", Group::kPage, u"Actualiser la page", "cmd+r",
     kInMenu},
    {IDC_RELOAD_BYPASSING_CACHE, "hard-reload", Group::kPage,
     u"Actualiser la page en rechargeant tout", "shift+cmd+r", kInMenu},
    {IDC_STOP, "stop", Group::kPage, u"Arrêter le chargement", "cmd+.",
     kInMenu},
    {IDC_HOME, "home", Group::kPage, u"Page d’accueil", "shift+cmd+h",
     kInMenu},
    {IDC_BRO_COPY_LINK, "copy-link", Group::kPage, u"Copier l’adresse", ""},
    {IDC_FIND, "find", Group::kPage, u"Rechercher dans la page", "cmd+f",
     kInMenu},
    {IDC_FIND_NEXT, "find-next", Group::kPage, u"Résultat suivant", "cmd+g",
     kInMenu},
    {IDC_FIND_PREVIOUS, "find-previous", Group::kPage, u"Résultat précédent",
     "shift+cmd+g", kInMenu},
    {IDC_FOCUS_SEARCH, "search-web", Group::kPage, u"Rechercher sur le web",
     "alt+cmd+f", kInMenu},
    {IDC_ZOOM_PLUS, "zoom-in", Group::kPage, u"Agrandir la page",
     "cmd+plus cmd+=", kInMenu},
    {IDC_ZOOM_MINUS, "zoom-out", Group::kPage, u"Réduire la page", "cmd+-",
     kInMenu},
    {IDC_ZOOM_NORMAL, "zoom-reset", Group::kPage, u"Taille normale de la page",
     "cmd+0", kInMenu},
    {IDC_BRO_READER, "reader", Group::kPage, u"Mode lecture", "ctrl+cmd+r",
     kInMenu},
    {IDC_BRO_CAPTURE, "capture", Group::kPage, u"Capturer la page",
     "shift+cmd+2"},
    {IDC_BRO_MINI_PLAYER, "mini-player", Group::kPage, u"Mini lecteur",
     "shift+cmd+p"},
    {IDC_SAVE_PAGE, "save-page", Group::kPage, u"Enregistrer la page",
     "shift+cmd+s", kInMenu},
    {IDC_PRINT, "print", Group::kPage, u"Imprimer", "cmd+p", kInMenu},
    {IDC_BASIC_PRINT, "system-print", Group::kPage,
     u"Imprimer avec la fenêtre de macOS", "alt+cmd+p", kInMenu},
    {IDC_OPEN_FILE, "open-file", Group::kPage, u"Ouvrir un fichier", "cmd+o",
     kInMenu},

    // Fenêtre.
    {IDC_NEW_WINDOW, "new-window", Group::kWindow, u"Nouvelle fenêtre",
     "cmd+n", kInMenu},
    {IDC_NEW_INCOGNITO_WINDOW, "new-private-window", Group::kWindow,
     u"Nouvelle fenêtre privée", "shift+cmd+n", kInMenu},
    {IDC_CLOSE_WINDOW, "close-window", Group::kWindow, u"Fermer la fenêtre",
     "shift+cmd+w", kInMenu},
    {IDC_TOGGLE_VERTICAL_TABS_COLLAPSE, "sidebar", Group::kWindow,
     u"Afficher ou masquer la barre latérale", "cmd+s", kInMenu},
    {IDC_BRO_TOGGLE_TOOLBAR, "toolbar", Group::kWindow,
     u"Afficher ou masquer la barre d’adresse", "shift+cmd+d", kInMenu},
    {IDC_BRO_TOGGLE_DEV_MODE, "dev-mode", Group::kDeveloper,
     // Its menu item shows no shortcut: a text field keeps ⌃D.
     u"Mode développeur", "ctrl+d", kNotWhileTyping},
    {IDC_BRO_LAYOUTS, "layouts", Group::kWindow, u"Dispositions",
     "ctrl+cmd+l", kInMenu},
    {IDC_BRO_LAYOUT_1, "layout", Group::kWindow, u"Disposition $1",
     "ctrl+shift+#", kNone, 9},
    {IDC_BRO_SEND_TO_SCREEN_1, "send-to-screen", Group::kWindow,
     u"Envoyer l’onglet sur l’écran $1", "ctrl+cmd+#", kNone, 9},
    {IDC_BRO_FULLSCREEN_ON_SCREEN_1, "full-screen-on-screen", Group::kWindow,
     u"Envoyer l’onglet en plein écran sur l’écran $1", "ctrl+alt+cmd+#",
     kNone, 9},
    {IDC_TOGGLE_FULLSCREEN_TOOLBAR, "full-screen-toolbar", Group::kWindow,
     u"Garder la barre d’outils en plein écran", "shift+cmd+f",
     kInMenu | kUnlisted},
    {IDC_FOCUS_NEXT_PANE, "next-pane", Group::kWindow,
     u"Zone suivante de la fenêtre", "alt+cmd+down", kUnlisted},
    {IDC_FOCUS_PREVIOUS_PANE, "previous-pane", Group::kWindow,
     u"Zone précédente de la fenêtre", "alt+cmd+up", kUnlisted},
    {IDC_FOCUS_INACTIVE_POPUP_FOR_ACCESSIBILITY, "focus-popup", Group::kWindow,
     u"Aller au message affiché", "alt+shift+cmd+a", kUnlisted},

    // Bro.
    {IDC_BRO_LITTLE_BRO, "little-bro", Group::kBro, u"Nouveau Little Bro",
     "alt+cmd+n", kInMenu},
    {IDC_BRO_FOCUS, "focus", Group::kBro, u"Mode focus", "ctrl+shift+f",
     kInMenu},
    {IDC_SHOW_HISTORY, "history", Group::kBro, u"Historique", "cmd+y",
     kInMenu},
    {IDC_SHOW_DOWNLOADS, "downloads", Group::kBro, u"Téléchargements",
     "shift+cmd+j alt+cmd+l", kInMenu},
    {IDC_BRO_RESOURCES, "resources", Group::kBro, u"Ressources", "alt+cmd+r"},
    {IDC_CLEAR_BROWSING_DATA, "clear-data", Group::kBro,
     u"Effacer les données de navigation", "shift+cmd+backspace", kInMenu},
    {IDC_BRO_SETTINGS, "settings", Group::kBro, u"Réglages de Bro", "cmd+,",
     kInMenu},
    {IDC_OPTIONS, "advanced-settings", Group::kBro, u"Réglages avancés",
     "alt+cmd+,", kInMenu},
    {IDC_MANAGE_EXTENSIONS, "extensions", Group::kBro, u"Extensions", "",
     kInMenu},
    {IDC_HELP_PAGE_VIA_MENU, "help", Group::kBro, u"Aide", "cmd+?", kInMenu},
    {IDC_SHOW_AVATAR_MENU, "profiles", Group::kBro, u"Profils", "shift+cmd+m",
     kUnlisted},
    {IDC_SHOW_BOOKMARK_BAR, "bookmark-bar", Group::kBro, u"Barre de favoris",
     "shift+cmd+b", kInMenu | kUnlisted},
    {IDC_SHOW_BOOKMARK_MANAGER, "bookmark-manager", Group::kBro,
     u"Gestionnaire de favoris", "alt+cmd+b", kInMenu | kUnlisted},
    {IDC_BOOKMARK_ALL_TABS, "bookmark-all-tabs", Group::kBro,
     u"Ajouter tous les onglets aux favoris", "",
     kInMenu | kUnlisted},

    // Développeur.
    {IDC_DEV_TOOLS, "dev-tools", Group::kDeveloper,
     u"Outils de développement", "alt+cmd+i", kInMenu},
    {IDC_DEV_TOOLS_CONSOLE, "console", Group::kDeveloper, u"Console",
     "alt+cmd+j", kInMenu},
    {IDC_DEV_TOOLS_INSPECT, "inspect", Group::kDeveloper,
     u"Inspecter un élément", "alt+cmd+c shift+cmd+c", kInMenu},
    {IDC_VIEW_SOURCE, "view-source", Group::kDeveloper,
     u"Code source de la page", "alt+cmd+u", kInMenu},
    {IDC_TASK_MANAGER_MAIN_MENU, "task-manager", Group::kDeveloper,
     u"Gestionnaire de tâches", "", kInMenu},
};

// macOS's and text editing's. Written as ParseShortcut reads them.
struct Reserved {
  std::string_view shortcuts;
  std::u16string_view use;
};
constexpr Reserved kReserved[] = {
    {"cmd+c", u"Copier"},
    {"cmd+v", u"Coller"},
    {"shift+cmd+v alt+shift+cmd+v", u"Coller sans la mise en forme"},
    {"cmd+x", u"Couper"},
    {"cmd+z", u"Annuler"},
    {"shift+cmd+z", u"Rétablir"},
    {"cmd+a", u"Tout sélectionner"},
    {"cmd+e", u"Utiliser la sélection pour la recherche"},
    {"cmd+j", u"Aller à la sélection"},
    {"cmd+: cmd+;", u"Orthographe"},
    {"cmd+q", u"Quitter Bro"},
    {"shift+cmd+q alt+shift+cmd+q", u"Fermer la session du Mac"},
    {"ctrl+cmd+q", u"Verrouiller l’écran"},
    {"cmd+h", u"Masquer Bro"},
    {"alt+cmd+h", u"Masquer les autres apps"},
    {"cmd+m alt+cmd+m", u"Réduire la fenêtre"},
    {"alt+shift+cmd+w", u"Fermer toutes les fenêtres"},
    {"ctrl+cmd+f", u"Plein écran"},
    {"cmd+tab shift+cmd+tab", u"Changer d’app"},
    {"cmd+` shift+cmd+`", u"Changer de fenêtre"},
    {"cmd+space alt+cmd+space", u"Spotlight"},
    {"ctrl+space ctrl+alt+space", u"Changer la langue du clavier"},
    {"ctrl+cmd+space", u"Emoji et symboles"},
    {"alt+cmd+escape alt+shift+cmd+escape", u"Forcer à quitter"},
    {"shift+cmd+3 shift+cmd+4 shift+cmd+5 shift+cmd+6 ctrl+shift+cmd+3 "
     "ctrl+shift+cmd+4",
     u"Capture d’écran de macOS"},
    {"alt+cmd+d", u"Masquer le Dock"},
    {"ctrl+left ctrl+right ctrl+up ctrl+down", u"Mission Control"},
    {"shift+cmd+i", u"Envoyer la page par e-mail"},
    {"cmd+left cmd+right cmd+up cmd+down shift+cmd+left shift+cmd+right "
     "shift+cmd+up shift+cmd+down alt+left alt+right alt+up alt+down "
     "alt+shift+left alt+shift+right alt+shift+up alt+shift+down",
     u"Déplacer le curseur"},
    {"cmd+backspace alt+backspace alt+delete cmd+delete",
     u"Effacer du texte"},
    {"f7", u"Se déplacer dans la page au clavier"},
    {"f12", u"Outils de développement"},
};

std::vector<Shortcut> ParseAll(std::string_view text) {
  std::vector<Shortcut> shortcuts;
  for (std::string_view one : base::SplitStringPiece(
           text, " ", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    std::optional<Shortcut> shortcut = ParseShortcut(one);
    CHECK(shortcut) << one;
    shortcuts.push_back(*std::move(shortcut));
  }
  return shortcuts;
}

}  // namespace

std::u16string GroupTitle(Group group) {
  switch (group) {
    case Group::kTabs:
      return Tr(u"Onglets");
    case Group::kSpaces:
      return Tr(u"Spaces");
    case Group::kPage:
      return Tr(u"Page");
    case Group::kWindow:
      return Tr(u"Fenêtre");
    case Group::kBro:
      return Tr(u"Bro");
    case Group::kDeveloper:
      return Tr(u"Développeur");
  }
}

std::u16string Command::Title() const {
  return number ? Tr(title, {base::NumberToString16(number)}) : Tr(title);
}

const std::vector<Command>& Commands() {
  static const base::NoDestructor<std::vector<Command>> commands([] {
    std::vector<Command> list;
    for (const Entry& entry : kEntries) {
      for (int i = 0; i < entry.count; ++i) {
        Command command;
        command.id = entry.id + i;
        command.name = std::string(entry.name);
        command.group = entry.group;
        command.title = entry.title;
        std::string defaults(entry.defaults);
        if (entry.count > 1) {
          command.number = i + 1;
          const std::string number = base::NumberToString(i + 1);
          command.name += "-" + number;
          base::ReplaceChars(defaults, "#", number, &defaults);
        }
        command.defaults = ParseAll(defaults);
        command.in_menu = entry.flags & kInMenu;
        command.unlisted = entry.flags & kUnlisted;
        command.not_while_typing = entry.flags & kNotWhileTyping;
        list.push_back(std::move(command));
      }
    }
    return list;
  }());
  return *commands;
}

const Command* FindCommand(int id) {
  const auto it = std::ranges::find(Commands(), id, &Command::id);
  return it == Commands().end() ? nullptr : &*it;
}

const Command* FindCommandByName(std::string_view name) {
  const auto it = std::ranges::find(Commands(), name, &Command::name);
  return it == Commands().end() ? nullptr : &*it;
}

bool IsDelayedShortcut(const Shortcut& shortcut) {
  return shortcut.modifiers == kCommand &&
         (shortcut.key == "left" || shortcut.key == "right");
}

Check CheckShortcut(const Shortcut& shortcut) {
  static const base::NoDestructor<
      std::vector<std::pair<Shortcut, std::u16string_view>>>
      reserved([] {
        std::vector<std::pair<Shortcut, std::u16string_view>> list;
        for (const Reserved& entry : kReserved) {
          for (Shortcut& one : ParseAll(entry.shortcuts)) {
            list.emplace_back(std::move(one), entry.use);
          }
        }
        return list;
      }());
  for (const auto& [one, use] : *reserved) {
    if (one == shortcut) {
      return {Problem::kReserved, Tr(use)};
    }
  }
  if (!(shortcut.modifiers & (kCommand | kControl | kOption)) &&
      !shortcut.IsFunctionKey()) {
    return {Problem::kNeedsModifier, {}};
  }
  return {};
}

}  // namespace bro::shortcuts
