#include "app/macmenus.h"

#import <AppKit/AppKit.h>

namespace {

// Known by what it does, since its title is translated.
bool autoFill(NSMenuItem* item) {
  for (NSMenuItem* inside in item.submenu.itemArray) {
    if ([NSStringFromSelector(inside.action) hasPrefix:@"_handleInsertFrom"]) return true;
  }
  return false;
}

}  // namespace

void tidyMenus() {
  [NSUserDefaults.standardUserDefaults registerDefaults:@{@"NSDisabledDictationMenuItem": @YES, @"NSDisabledCharacterPaletteMenuItem": @YES}];
  // A context menu gets AutoFill from a menu of the system's own, so every menu
  // is looked at.
  [NSNotificationCenter.defaultCenter
      addObserverForName:NSMenuDidAddItemNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification* added) {
                NSMenu* menu = added.object;
                const NSInteger at = [added.userInfo[@"NSMenuItemIndex"] integerValue];
                if (at < 0 || at >= menu.numberOfItems) return;
                NSMenuItem* item = [menu itemAtIndex:at];
                if (!autoFill(item)) return;
                item.hidden = YES;
                // The line that macOS puts above it.
                if (at > 0 && [menu itemAtIndex:at - 1].separatorItem) [menu itemAtIndex:at - 1].hidden = YES;
              }];
}
