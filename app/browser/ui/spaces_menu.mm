#include "bro/browser/ui/spaces_menu.h"

#import <Cocoa/Cocoa.h>

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "bro/browser/shortcuts/shortcut_hook.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/command_bar_hook.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/spaces_menu_hook.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "skia/ext/skia_utils_mac.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image.h"
#include "url/gurl.h"

// A menu item's action: runs its closure (the item keeps it, as its
// represented object; its target is weak).
@interface BroMenuAction : NSObject
- (instancetype)initWithClosure:(base::RepeatingClosure)closure;
- (void)run:(id)sender;
@end

@implementation BroMenuAction {
  base::RepeatingClosure _closure;
}

- (instancetype)initWithClosure:(base::RepeatingClosure)closure {
  if ((self = [super init])) {
    _closure = std::move(closure);
  }
  return self;
}

- (void)run:(id)sender {
  _closure.Run();
}

@end

namespace bro {

namespace {

// At most this many archived tabs listed (the command bar finds the others).
constexpr size_t kArchiveListed = 15;

NSMenuItem* Item(const std::u16string& title, base::RepeatingClosure run) {
  NSMenuItem* item =
      [[NSMenuItem alloc] initWithTitle:base::SysUTF16ToNSString(title)
                                 action:@selector(run:)
                          keyEquivalent:@""];
  BroMenuAction* action =
      [[BroMenuAction alloc] initWithClosure:std::move(run)];
  item.target = action;
  item.representedObject = action;
  return item;
}

NSMenuItem* Disabled(const std::u16string& title) {
  NSMenuItem* item =
      [[NSMenuItem alloc] initWithTitle:base::SysUTF16ToNSString(title)
                                 action:nil
                          keyEquivalent:@""];
  item.enabled = NO;
  return item;
}

// A section's title ("Favoris", "Spaces").
NSMenuItem* Header(const std::u16string& title) {
  if (@available(macOS 14, *)) {
    return [NSMenuItem
        sectionHeaderWithTitle:base::SysUTF16ToNSString(title)];
  }
  return Disabled(title);
}

// A Space's color, as its pastille: a 10 px dot.
NSImage* Dot(SkColor color) {
  NSColor* ns_color = skia::SkColorToSRGBNSColor(color);
  return [NSImage imageWithSize:NSMakeSize(10, 10)
                        flipped:NO
                 drawingHandler:^BOOL(NSRect rect) {
                   [ns_color setFill];
                   [[NSBezierPath bezierPathWithOvalInRect:rect] fill];
                   return YES;
                 }];
}

// A site's icon, once known (the next opening otherwise).
NSImage* SiteImage(SpacesController* controller, const std::string& url) {
  const ui::ImageModel icon = StableSiteIcon(
      controller->profile(), GURL(url), controller->SiteIconReadyCallback());
  if (!icon.IsImage()) {
    return nil;
  }
  NSImage* image = icon.GetImage().ToNSImage();
  image.size = NSMakeSize(16, 16);
  return image;
}

std::u16string TitleOf(const std::string& title, const std::string& url) {
  return base::UTF8ToUTF16(title.empty() ? GURL(url).host() : title);
}

// A Space's pinned sites, its folders as submenus.
void AddPinned(NSMenu* menu,
               SpacesController* controller,
               const std::string& space_id,
               const spaces::PinnedTree& entries) {
  NSImage* folder = [NSImage imageWithSystemSymbolName:@"folder"
                              accessibilityDescription:nil];
  for (const spaces::PinnedEntry& entry : entries) {
    if (entry.is_folder()) {
      NSMenuItem* item =
          Disabled(base::UTF8ToUTF16(entry.title));
      item.enabled = YES;
      item.image = folder;
      NSMenu* submenu = [[NSMenu alloc] initWithTitle:item.title];
      AddPinned(submenu, controller, space_id, entry.children);
      if (submenu.numberOfItems == 0) {
        [submenu addItem:Disabled(Tr(u"Dossier vide"))];
      }
      item.submenu = submenu;
      [menu addItem:item];
      continue;
    }
    NSMenuItem* item = Item(
        TitleOf(entry.title, entry.url),
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> c, std::string space,
               std::string entry) {
              if (c) {
                // In its Space.
                c->ActivateSpace(space);
                c->OpenEntry(entry);
              }
            },
            controller->GetWeakPtr(), space_id, entry.id));
    item.image = SiteImage(controller, entry.url);
    item.toolTip = base::SysUTF8ToNSString(entry.url);
    [menu addItem:item];
  }
}

void Log(NSMenu* menu, const std::string& indent) {
  for (NSMenuItem* item in menu.itemArray) {
    if (item.isSeparatorItem) {
      LOG(ERROR) << "Bro spaces-menu: " << indent << "---";
      continue;
    }
    LOG(ERROR) << "Bro spaces-menu: " << indent
               << base::SysNSStringToUTF8(item.title)
               << (item.state == NSControlStateValueOn ? " ✓" : "")
               << (item.keyEquivalent.length
                       ? " ⌘" + base::SysNSStringToUTF8(item.keyEquivalent)
                       : "")
               << (item.image ? " [image]" : "")
               << (item.action ? "" : " (inactif)");
    if (item.submenu) {
      Log(item.submenu, indent + "  ");
    }
  }
}

NSMenuItem* Find(NSMenu* menu, NSString* title) {
  for (NSMenuItem* item in menu.itemArray) {
    if ([item.title isEqualToString:title] && item.action) {
      return item;
    }
    if (item.submenu) {
      if (NSMenuItem* found = Find(item.submenu, title)) {
        return found;
      }
    }
  }
  return nil;
}

}  // namespace

void TestSpacesMenu(const std::string& title) {
  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Spaces"];
  MaybeFillSpacesMenu(menu);
  Log(menu, "");
  if (title.empty()) {
    return;
  }
  NSMenuItem* item = Find(menu, base::SysUTF8ToNSString(title));
  LOG(ERROR) << "Bro spaces-menu: run " << title << " -> " << (item != nil);
  if (item) {
    [NSApp sendAction:item.action to:item.target from:item];
  }
}

void InstallSpacesMenu() {
  SetSpacesMenuFiller(base::BindRepeating(&FillSpacesMenu));
}

void FillSpacesMenu(NSMenu* menu) {
  [menu removeAllItems];
  BrowserWindowInterface* window =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  SpacesController* controller =
      window ? SpacesController::FromWindow(window) : nullptr;
  if (!controller) {
    [menu addItem:Disabled(Tr(u"Aucune fenêtre"))];
    return;
  }
  const base::WeakPtr<SpacesController> weak = controller->GetWeakPtr();

  // The shown tab.
  NSMenuItem* pin = Item(Tr(u"Épingler l’onglet"),
                         base::BindRepeating(
                             [](base::WeakPtr<SpacesController> c) {
                               if (c) {
                                 c->PinActiveTab();
                               }
                             },
                             weak));
  shortcuts::TrackMenuItem(pin, IDC_BOOKMARK_THIS_TAB);
  [menu addItem:pin];
  [menu addItem:Item(Tr(u"Ajouter aux favoris"),
                     base::BindRepeating(
                         [](base::WeakPtr<SpacesController> c) {
                           if (c && c->ActiveTab()) {
                             c->AddFavorite(c->ActiveTab());
                           }
                         },
                         weak))];

  // The favorites (the grid's).
  if (!controller->favorites().empty()) {
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItem:Header(Tr(u"Favoris"))];
    for (const spaces::Favorite& favorite : controller->favorites()) {
      NSMenuItem* item = Item(
          TitleOf(favorite.title, favorite.url),
          base::BindRepeating(
              [](base::WeakPtr<SpacesController> c, std::string id) {
                if (c) {
                  c->OpenFavorite(id);
                }
              },
              weak, favorite.id));
      item.image = SiteImage(controller, favorite.url);
      item.toolTip = base::SysUTF8ToNSString(favorite.url);
      [menu addItem:item];
    }
  }

  // Each Space and its pinned sites.
  [menu addItem:[NSMenuItem separatorItem]];
  [menu addItem:Header(Tr(u"Spaces"))];
  const std::string active = controller->active_space().id;
  for (const spaces::Space& space : controller->spaces()) {
    const std::u16string emoji = SpaceEmoji(space.icon);
    NSMenuItem* item = Disabled(
        (emoji.empty() ? u"" : emoji + u"  ") + base::UTF8ToUTF16(space.name));
    item.enabled = YES;
    if (emoji.empty()) {
      item.image = Dot(spaces::AccentColor(space.hue));
    }
    item.state = space.id == active ? NSControlStateValueOn
                                    : NSControlStateValueOff;
    NSMenu* submenu = [[NSMenu alloc] initWithTitle:item.title];
    [submenu addItem:Item(Tr(u"Afficher ce Space"),
                          base::BindRepeating(
                              [](base::WeakPtr<SpacesController> c,
                                 std::string id) {
                                if (c) {
                                  c->ActivateSpace(id);
                                }
                              },
                              weak, space.id))];
    [submenu addItem:[NSMenuItem separatorItem]];
    [submenu addItem:Header(Tr(u"Épinglés"))];
    AddPinned(submenu, controller, space.id, space.pinned);
    if (space.pinned.empty()) {
      [submenu addItem:Disabled(Tr(u"Aucun site épinglé"))];
    }
    item.submenu = submenu;
    [menu addItem:item];
  }

  // The shown Space's archive (its tabs closed for being unused, Little Bro
  // pages): the latest by day, to bring one back; the search of the command
  // bar for the others.
  [menu addItem:[NSMenuItem separatorItem]];
  NSMenuItem* archive = Disabled(Tr(u"Onglets archivés"));
  archive.enabled = YES;
  archive.image = [NSImage imageWithSystemSymbolName:@"archivebox"
                               accessibilityDescription:nil];
  NSMenu* archived = [[NSMenu alloc] initWithTitle:archive.title];
  const std::vector<spaces::ArchivedTab> tabs = controller->ActiveSpaceArchive();
  std::u16string section;
  for (size_t i = 0; i < tabs.size() && i < kArchiveListed; ++i) {
    if (std::u16string day = DaySection(tabs[i].archived); day != section) {
      section = std::move(day);
      [archived addItem:Header(section)];
    }
    NSMenuItem* tab = Item(
        TitleOf(tabs[i].title, tabs[i].url) + u"  ·  " +
            ArchivedWhen(tabs[i].archived),
        base::BindRepeating(
            [](base::WeakPtr<SpacesController> c, spaces::ArchivedTab tab) {
              if (c) {
                c->RestoreArchived(tab);
              }
            },
            weak, tabs[i]));
    tab.image = SiteImage(controller, tabs[i].url);
    tab.toolTip = base::SysUTF8ToNSString(tabs[i].url);
    [archived addItem:tab];
  }
  if (tabs.empty()) {
    [archived addItem:Disabled(Tr(u"Aucun onglet archivé"))];
  }
  [archived addItem:[NSMenuItem separatorItem]];
  [archived addItem:Item(Tr(u"Rechercher dans les archives"),
                         base::BindRepeating(
                             [](base::WeakPtr<SpacesController> c) {
                               // The command bar of its window.
                               ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
                                   [&](BrowserWindowInterface* w) {
                                     if (c && SpacesController::FromWindow(w) ==
                                                  c.get()) {
                                       ShowCommandBar(w);
                                       return false;
                                     }
                                     return true;
                                   });
                             },
                             weak))];
  NSMenuItem* clear = Item(
      Tr(u"Vider les archives…"),
      base::BindRepeating(
          [](base::WeakPtr<SpacesController> c) {
            NSAlert* alert = [[NSAlert alloc] init];
            alert.messageText =
                base::SysUTF16ToNSString(Tr(u"Vider les archives"));
            alert.informativeText = base::SysUTF16ToNSString(
                Tr(u"Les onglets archivés de ce Space seront oubliés."));
            NSButton* confirm =
                [alert addButtonWithTitle:base::SysUTF16ToNSString(
                                              Tr(u"Vider"))];
            confirm.hasDestructiveAction = YES;
            [alert addButtonWithTitle:base::SysUTF16ToNSString(
                                          Tr(u"Annuler"))];
            if ([alert runModal] == NSAlertFirstButtonReturn && c) {
              c->ClearActiveSpaceArchive();
            }
          },
          weak));
  clear.enabled = !tabs.empty();
  if (tabs.empty()) {
    clear.action = nil;
  }
  [archived addItem:clear];
  archive.submenu = archived;
  [menu addItem:archive];
}

}  // namespace bro
