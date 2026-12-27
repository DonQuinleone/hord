#include "app/macmenus.h"

#import <AppKit/AppKit.h>

void tidyMenus() {
  static Class const menuClass = NSClassFromString(@"QCocoaNSMenu");
  static Class const itemClass = NSClassFromString(@"QCocoaNSMenuItem");
  [NSNotificationCenter.defaultCenter
      addObserverForName:NSMenuDidAddItemNotification
                  object:nil
                   queue:nil
              usingBlock:^(NSNotification* added) {
                NSMenu* menu = added.object;
                const NSInteger at = [added.userInfo[@"NSMenuItemIndex"] integerValue];
                if (![menu isKindOfClass:menuClass] || menu == NSApp.windowsMenu || at < 0 || at >= menu.numberOfItems) return;
                NSMenuItem* item = [menu itemAtIndex:at];
                // The Edit menu keeps Dictation and Emoji & Symbols. AutoFill is
                // the one with a menu of its own.
                if (![item isKindOfClass:itemClass] && (item.submenu || !menu.supermenu)) item.hidden = YES;
              }];
}
