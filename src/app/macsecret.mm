#import <AppKit/AppKit.h>

#include <functional>

#include <QString>

std::function<bool()> copyToPasteboard(const QString& text) {
  NSPasteboard* board = NSPasteboard.generalPasteboard;
  // This keeps it off your other devices.
  [board prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
  [board setString:text.toNSString() forType:NSPasteboardTypeString];
  // Clipboard managers on macOS leave anything marked like this alone. See
  // nspasteboard.org.
  [board setString:@"" forType:@"org.nspasteboard.ConcealedType"];
  const NSInteger count = board.changeCount;
  return [board, count] {
    if (board.changeCount != count) return false;
    [board clearContents];
    return true;
  };
}
