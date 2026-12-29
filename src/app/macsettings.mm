#import <AppKit/AppKit.h>

#include <algorithm>
#include <memory>

#include <QQuickItem>
#include <QQuickView>

#include "app/logos.h"
#include "app/preferences.h"
#include "app/settings.h"

using Item = Preferences::Item;

static constexpr CGFloat kWidth = 620, kMargin = 20;

static NSString* text(const char* source) { return Preferences::tr(source).toNSString(); }

static NSString* plain(double number) { return [NSNumberFormatter localizedStringFromNumber:@(number) numberStyle:NSNumberFormatterDecimalStyle]; }

static NSImage* logo(const QString& icon) {
  if (icon.isEmpty()) return nil;
  const auto file = Logos::file(icon);
  NSString* symbol = icon == "macro" ? @"play" : @"diamond";
  NSImage* image = file.isEmpty() ? [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil] : [[NSImage alloc] initWithData:file.toNSData()];
  image.size = NSMakeSize(16, 16);
  [image setTemplate:YES];
  return image;
}

static NSTableCellView* cell(NSTableView* table, NSTableColumn* column, NSString* value, bool wraps = false, NSImage* image = nil) {
  NSTableCellView* view = [table makeViewWithIdentifier:column.identifier owner:nil];
  if (!view) {
    view = [NSTableCellView new];
    view.identifier = column.identifier;
    NSTextField* label = [NSTextField labelWithString:@""];
    label.lineBreakMode = wraps ? NSLineBreakByWordWrapping : NSLineBreakByTruncatingMiddle;
    label.maximumNumberOfLines = wraps ? 0 : 1;
    [label setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    label.translatesAutoresizingMaskIntoConstraints = NO;
    [view addSubview:label];
    view.textField = label;
    if (image) {
      NSImageView* picture = [NSImageView new];
      picture.translatesAutoresizingMaskIntoConstraints = NO;
      [view addSubview:picture];
      view.imageView = picture;
      [NSLayoutConstraint activateConstraints:@[
        [picture.leadingAnchor constraintEqualToAnchor:view.leadingAnchor],
        [picture.centerYAnchor constraintEqualToAnchor:view.centerYAnchor],
        [picture.widthAnchor constraintEqualToConstant:16],
      ]];
    }
    [NSLayoutConstraint activateConstraints:@[
      [label.leadingAnchor constraintEqualToAnchor:view.leadingAnchor constant:image ? 24 : 0],
      [label.trailingAnchor constraintLessThanOrEqualToAnchor:view.trailingAnchor],
      [label.centerYAnchor constraintEqualToAnchor:view.centerYAnchor],
      [label.topAnchor constraintGreaterThanOrEqualToAnchor:view.topAnchor constant:wraps ? 4 : 0],
    ]];
  }
  view.textField.stringValue = value;
  view.imageView.image = image;
  return view;
}

static NSTableView* tableWithColumns(NSArray<NSString*>* titles, id owner) {
  NSTableView* table = [NSTableView new];
  for (NSString* title in titles) {
    NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:title];
    column.title = title;
    column.resizingMask = NSTableColumnAutoresizingMask;
    [table addTableColumn:column];
  }
  table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
  table.dataSource = owner;
  table.delegate = owner;
  return table;
}

static NSScrollView* scrolling(NSTableView* table, CGFloat height) {
  NSScrollView* scroll = [NSScrollView new];
  scroll.documentView = table;
  scroll.hasVerticalScroller = YES;
  scroll.borderType = NSBezelBorder;
  [scroll.heightAnchor constraintEqualToConstant:height].active = YES;
  return scroll;
}

static NSStackView* stack(NSUserInterfaceLayoutOrientation orientation, NSArray<NSView*>* views) {
  NSStackView* result = [NSStackView stackViewWithViews:views];
  result.orientation = orientation;
  result.alignment = orientation == NSUserInterfaceLayoutOrientationVertical ? NSLayoutAttributeLeading : NSLayoutAttributeCenterY;
  result.spacing = 8;
  return result;
}

// The key Qt would report for an event.
static int qtKey(NSEvent* event) {
  NSString* characters = event.charactersIgnoringModifiers;
  if (characters.length == 0) return 0;
  const unichar c = [characters characterAtIndex:0];
  switch (c) {
    case NSUpArrowFunctionKey: return Qt::Key_Up;
    case NSDownArrowFunctionKey: return Qt::Key_Down;
    case NSLeftArrowFunctionKey: return Qt::Key_Left;
    case NSRightArrowFunctionKey: return Qt::Key_Right;
    case NSHomeFunctionKey: return Qt::Key_Home;
    case NSEndFunctionKey: return Qt::Key_End;
    case NSPageUpFunctionKey: return Qt::Key_PageUp;
    case NSPageDownFunctionKey: return Qt::Key_PageDown;
    case NSDeleteFunctionKey: return Qt::Key_Delete;
    case NSDeleteCharacter: return Qt::Key_Backspace;
    case NSCarriageReturnCharacter: return Qt::Key_Return;
    case NSEnterCharacter: return Qt::Key_Enter;
    case NSTabCharacter: return Qt::Key_Tab;
    case NSBackTabCharacter: return Qt::Key_Backtab;
    case 0x1b: return Qt::Key_Escape;
    default: break;
  }
  if (c >= NSF1FunctionKey && c <= NSF35FunctionKey) return Qt::Key_F1 + (c - NSF1FunctionKey);
  return [characters.uppercaseString characterAtIndex:0];
}

static int qtModifiers(NSEvent* event) {
  int result = 0;
  if (event.modifierFlags & NSEventModifierFlagShift) result |= int(Qt::ShiftModifier);
  if (event.modifierFlags & NSEventModifierFlagCommand) result |= int(Qt::ControlModifier);
  if (event.modifierFlags & NSEventModifierFlagControl) result |= int(Qt::MetaModifier);
  if (event.modifierFlags & NSEventModifierFlagOption) result |= int(Qt::AltModifier);
  return result;
}

// Looks like any other pop-up button, but its list has a search.
@interface HordPickerButton : NSPopUpButton
@end

@implementation HordPickerButton
- (void)mouseDown:(NSEvent*)event { [self performClick:nil]; }
- (void)performClick:(id)sender { [self sendAction:self.action to:self.target]; }
- (BOOL)accessibilityPerformPress {
  [self performClick:nil];
  return YES;
}
- (BOOL)accessibilityPerformShowMenu { return [self accessibilityPerformPress]; }
@end

// A list to search, shown beside the button for one setting.
@interface HordPicker : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate, NSPopoverDelegate>
@property NSPopover* popover;
@end

@implementation HordPicker {
  const Item* _item;
  QList<Preferences::Option> _shown;
  NSSearchField* _search;
  NSTableView* _table;
  BOOL _filling;
}

- (instancetype)initWithItem:(const Item*)item {
  self = [super initWithNibName:nil bundle:nil];
  _item = item;
  return self;
}

- (void)loadView {
  _search = [NSSearchField new];
  _search.delegate = self;
  _search.accessibilityLabel = _item->title.toNSString();
  _table = tableWithColumns(@[ @"" ], self);
  _table.headerView = nil;
  _table.target = self;
  _table.action = @selector(choose);
  _table.accessibilityLabel = _item->title.toNSString();
  NSScrollView* scroll = scrolling(_table, 320);
  NSStackView* all = stack(NSUserInterfaceLayoutOrientationVertical, @[ _search, scroll ]);
  all.edgeInsets = NSEdgeInsetsMake(12, 12, 12, 12);
  [scroll.widthAnchor constraintEqualToConstant:280].active = YES;
  [_search.widthAnchor constraintEqualToAnchor:scroll.widthAnchor].active = YES;
  self.view = all;
  [self fill];
}

- (void)viewDidAppear {
  [super viewDidAppear];
  [self.view.window makeFirstResponder:_search];
  [_table scrollRowToVisible:_table.selectedRow];
}

- (void)fill {
  const auto words = QString::fromNSString(_search.stringValue).toLower().split(' ', Qt::SkipEmptyParts);
  const auto chosen = _item->get ? _item->get().toString() : QString();
  _shown.clear();
  NSInteger row = 0;
  for (const auto& option : _item->options()) {
    if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return option.label.toLower().contains(word); })) continue;
    if (option.value == chosen) row = _shown.size();
    _shown.append(option);
  }
  _filling = YES;
  [_table reloadData];
  if (!_shown.isEmpty()) [self select:row];
  _filling = NO;
}

- (void)select:(NSInteger)row {
  row = std::clamp<NSInteger>(row, 0, _shown.size() - 1);
  [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
  [_table scrollRowToVisible:row];
}

- (void)choose {
  const NSInteger row = _table.selectedRow;
  if (row >= 0 && row < _shown.size()) _item->set(_shown[row].value);
  [self.popover close];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table { return _shown.size(); }
- (NSView*)tableView:(NSTableView*)table viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
  return cell(table, column, _shown[row].label.toNSString());
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification {
  const NSInteger row = _table.selectedRow;
  if (!_filling && _item->preview && row >= 0 && row < _shown.size()) _item->preview(_shown[row].value);
}
- (void)controlTextDidChange:(NSNotification*)notification {
  [self fill];
  [self tableViewSelectionDidChange:notification];
}
- (BOOL)control:(NSControl*)control textView:(NSTextView*)view doCommandBySelector:(SEL)command {
  if (_shown.isEmpty() && command != @selector(cancelOperation:)) return NO;
  if (command == @selector(moveDown:)) [self select:_table.selectedRow + 1];
  else if (command == @selector(moveUp:)) [self select:_table.selectedRow - 1];
  else if (command == @selector(scrollPageDown:)) [self select:_table.selectedRow + 10];
  else if (command == @selector(scrollPageUp:)) [self select:_table.selectedRow - 10];
  else if (command == @selector(insertNewline:)) [self choose];
  else if (command == @selector(cancelOperation:)) [self.popover close];
  else return NO;
  return YES;
}
- (void)popoverWillClose:(NSNotification*)notification {
  if (_item->preview) _item->preview({});
}
@end

static NSPasteboardType const kRow = @"io.github.donquinleone.hord.row";

// Rows that can be added, removed and put in order.
@interface HordList : NSViewController <NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation HordList {
  const Item* _item;
  QList<Preferences::Row> _rows;
  NSTableView* _table;
  NSSegmentedControl* _buttons;
  // What is being added: its kind, when there are several, and what to ask for.
  QString _way;
  NSString* _asks;
  QList<Preferences::Field> _fields;
}

- (instancetype)initWithItem:(const Item*)item {
  self = [super initWithNibName:nil bundle:nil];
  _item = item;
  return self;
}

- (void)loadView {
  NSTextField* title = [NSTextField labelWithString:[_item->title.toNSString() stringByAppendingString:@":"]];
  _table = tableWithColumns(@[ @"name", @"detail" ], self);
  _table.headerView = nil;
  _table.usesAutomaticRowHeights = YES;
  _table.accessibilityLabel = _item->title.toNSString();
  NSScrollView* scroll = scrolling(_table, _item->move ? 214 : 118);
  NSStackView* all = stack(NSUserInterfaceLayoutOrientationVertical, @[ title, scroll ]);
  if (_item->remove) {
    NSMutableArray* images = [NSMutableArray arrayWithObjects:[NSImage imageNamed:NSImageNameAddTemplate], [NSImage imageNamed:NSImageNameRemoveTemplate], nil];
    if (_item->move) {
      [images addObject:[NSImage imageWithSystemSymbolName:@"chevron.up" accessibilityDescription:text("Move Up")]];
      [images addObject:[NSImage imageWithSystemSymbolName:@"chevron.down" accessibilityDescription:text("Move Down")]];
      [_table registerForDraggedTypes:@[ kRow ]];
    }
    _buttons = [NSSegmentedControl segmentedControlWithImages:images
                                                 trackingMode:NSSegmentSwitchTrackingMomentary
                                                       target:self
                                                       action:@selector(pressed)];
    [_buttons setToolTip:text("Add") forSegment:0];
    [_buttons setToolTip:text("Remove") forSegment:1];
    if (_item->move) {
      [_buttons setToolTip:text("Move Up") forSegment:2];
      [_buttons setToolTip:text("Move Down") forSegment:3];
    }
    [_buttons imageForSegment:0].accessibilityDescription = text("Add");
    [_buttons imageForSegment:1].accessibilityDescription = text("Remove");
    [all addArrangedSubview:_buttons];
  }
  [scroll.widthAnchor constraintEqualToConstant:kWidth - 2 * kMargin].active = YES;
  self.view = all;
  [self refresh];
}

- (void)refresh {
  const NSInteger row = _table.selectedRow;
  _rows = _item->rows();
  [_table reloadData];
  if (row >= 0 && row < _rows.size()) [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
  [self enableButtons];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table { return _rows.size(); }
- (NSView*)tableView:(NSTableView*)table viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
  const bool detail = [column.identifier isEqualToString:@"detail"];
  NSTableCellView* view = cell(table, column, (detail ? _rows[row].detail : _rows[row].name).toNSString(), detail, detail ? nil : logo(_rows[row].icon));
  if (detail) view.textField.textColor = NSColor.secondaryLabelColor;
  return view;
}
- (void)enableButtons {
  const NSInteger row = _table.selectedRow;
  [_buttons setEnabled:row >= 0 forSegment:1];
  if (!_item->move) return;
  [_buttons setEnabled:row > 0 forSegment:2];
  [_buttons setEnabled:row >= 0 && row + 1 < _rows.size() forSegment:3];
}
- (void)move:(NSInteger)from to:(NSInteger)to {
  [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:to] byExtendingSelection:NO];
  _item->move(int(from), int(to));
  [_table scrollRowToVisible:to];
}
- (id<NSPasteboardWriting>)tableView:(NSTableView*)table pasteboardWriterForRow:(NSInteger)row {
  if (!_item->move) return nil;
  NSPasteboardItem* dragged = [NSPasteboardItem new];
  [dragged setString:@(row).stringValue forType:kRow];
  return dragged;
}
- (NSDragOperation)tableView:(NSTableView*)table validateDrop:(id<NSDraggingInfo>)info proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)operation {
  return info.draggingSource == table && operation == NSTableViewDropAbove ? NSDragOperationMove : NSDragOperationNone;
}
- (BOOL)tableView:(NSTableView*)table acceptDrop:(id<NSDraggingInfo>)info row:(NSInteger)row dropOperation:(NSTableViewDropOperation)operation {
  const NSInteger from = [info.draggingPasteboard stringForType:kRow].integerValue;
  const NSInteger to = row > from ? row - 1 : row;
  if (to != from) [self move:from to:to];
  return to != from;
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification { [self enableButtons]; }

- (void)pressed {
  if (const NSInteger row = _table.selectedRow; _buttons.selectedSegment >= 2) return [self move:row to:_buttons.selectedSegment == 2 ? row - 1 : row + 1];
  if (_buttons.selectedSegment == 1) {
    if (_table.selectedRow >= 0) _item->remove(int(_table.selectedRow));
    return;
  }
  if (_item->options) {
    NSPopover* popover = [NSPopover new];
    HordPicker* picker = [[HordPicker alloc] initWithItem:_item];
    picker.popover = popover;
    popover.contentViewController = picker;
    popover.behavior = NSPopoverBehaviorTransient;
    popover.delegate = picker;
    return [popover showRelativeToRect:_buttons.bounds ofView:_buttons preferredEdge:NSRectEdgeMaxY];
  }
  if (_item->ways) {
    NSMenu* menu = [NSMenu new];
    for (const auto& way : _item->ways()) {
      NSMenuItem* entry = [menu addItemWithTitle:(way.fields.isEmpty() ? way.title : way.title + "…").toNSString() action:@selector(choseWay:) keyEquivalent:@""];
      entry.target = self;
      entry.representedObject = way.id.toNSString();
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSMaxY(_buttons.bounds) + 4) inView:_buttons];
    return;
  }
  [self addWithFields:_item->fields title:_item->title];
}

- (void)choseWay:(NSMenuItem*)entry {
  _way = QString::fromNSString(entry.representedObject);
  for (const auto& way : _item->ways()) {
    if (way.id != _way) continue;
    if (way.fields.isEmpty()) [self add:@[]];
    else [self addWithFields:way.fields title:way.title];
  }
}

- (void)addWithFields:(const QList<Preferences::Field>&)fields title:(const QString&)title {
  _fields = fields;
  _asks = title.toNSString();
  if (_fields.size() == 1 && _fields[0].path) [self addPath];
  else [self addValues:nil];
}

- (void)addPath {
  NSOpenPanel* panel = [NSOpenPanel openPanel];
  panel.canChooseDirectories = YES;
  panel.message = _fields[0].title.toNSString();
  panel.prompt = text("Add");
  [panel beginSheetModalForWindow:self.view.window
                completionHandler:^(NSModalResponse response) {
                  if (response == NSModalResponseOK) [self add:@[ panel.URL.path.stringByAbbreviatingWithTildeInPath ]];
                }];
}

- (void)addValues:(NSArray<NSString*>*)values {
  NSAlert* alert = [NSAlert new];
  alert.messageText = _asks;
  alert.icon = [NSImage imageWithSystemSymbolName:@"plus" accessibilityDescription:nil];
  [alert addButtonWithTitle:text("Add")];
  [alert addButtonWithTitle:text("Cancel")];
  NSGridView* grid = [NSGridView gridViewWithNumberOfColumns:2 rows:0];
  grid.rowAlignment = NSGridRowAlignmentFirstBaseline;
  [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
  NSMutableArray<NSTextField*>* entries = [NSMutableArray array];
  for (const auto& field : _fields) {
    NSTextField* label = [NSTextField labelWithString:[field.title.toNSString() stringByAppendingString:@":"]];
    NSTextField* entry = [NSTextField textFieldWithString:values ? values[entries.count] : @""];
    entry.accessibilityLabel = field.title.toNSString();
    [entry.widthAnchor constraintEqualToConstant:220].active = YES;
    [grid addRowWithViews:@[ label, entry ]];
    [entries addObject:entry];
  }
  [grid setFrameSize:grid.fittingSize];
  alert.accessoryView = grid;
  alert.window.initialFirstResponder = entries.firstObject;
  [alert beginSheetModalForWindow:self.view.window
                completionHandler:^(NSModalResponse response) {
                  if (response == NSAlertFirstButtonReturn) [self add:[entries valueForKey:@"stringValue"]];
                }];
}

- (void)add:(NSArray<NSString*>*)values {
  QStringList list;
  if (_item->ways) list.append(_way);
  for (NSString* value in values) list.append(QString::fromNSString(value));
  const auto problem = _item->add(list);
  if (problem.isEmpty()) return;
  NSAlert* alert = [NSAlert new];
  alert.messageText = problem.toNSString();
  [alert beginSheetModalForWindow:self.view.window
                completionHandler:^(NSModalResponse) {
                  if (!self->_fields[0].path) [self addValues:values];
                }];
}
@end

// Every shortcut, and a way to press a new one.
@interface HordShortcuts : NSViewController <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property BOOL recording;
@end

@implementation HordShortcuts {
  Settings* _settings;
  QVariantList _rows;
  NSSearchField* _search;
  NSTableView* _table;
  NSButton *_change, *_remove, *_reset;
  NSTextField* _message;
}

- (instancetype)initWithSettings:(Settings*)settings {
  self = [super initWithNibName:nil bundle:nil];
  _settings = settings;
  return self;
}

- (void)loadView {
  _search = [NSSearchField new];
  _search.delegate = self;
  _search.placeholderString = text("Find a shortcut");
  _table = tableWithColumns(@[ text("Action"), text("Any Time"), text("Command Mode") ], self);
  _table.accessibilityLabel = text("Shortcuts");
  _table.target = self;
  _table.doubleAction = @selector(change);
  NSScrollView* scroll = scrolling(_table, 300);
  _change = [NSButton buttonWithTitle:text("Change") target:self action:@selector(change)];
  _remove = [NSButton buttonWithTitle:text("Remove") target:self action:@selector(removeShortcut)];
  _reset = [NSButton buttonWithTitle:text("Reset") target:self action:@selector(resetShortcut)];
  _message = [NSTextField labelWithString:@""];
  NSStackView* actions = stack(NSUserInterfaceLayoutOrientationHorizontal, @[ _change, _remove, _reset, _message ]);
  NSStackView* all = stack(NSUserInterfaceLayoutOrientationVertical, @[ _search, scroll, actions ]);
  [scroll.widthAnchor constraintEqualToConstant:kWidth - 2 * kMargin].active = YES;
  [_search.widthAnchor constraintEqualToAnchor:scroll.widthAnchor].active = YES;
  self.view = all;
  [self refresh];
}

- (void)focus { [self.view.window makeFirstResponder:_search]; }

- (QString)chosen {
  const NSInteger row = _table.selectedRow;
  return row >= 0 && row < _rows.size() ? _rows[row].toMap()["id"].toString() : QString();
}

- (void)refresh {
  const auto before = [self chosen];
  const auto words = QString::fromNSString(_search.stringValue).toLower().split(' ', Qt::SkipEmptyParts);
  _rows.clear();
  NSInteger row = 0;
  for (const auto& entry : _settings->shortcuts()) {
    const auto map = entry.toMap();
    const auto all = (map["label"].toString() + " " + map["keys"].toString() + " " + map["commandKeys"].toString()).toLower();
    if (!std::all_of(words.begin(), words.end(), [&](const QString& word) { return all.contains(word); })) continue;
    if (map["id"] == before) row = _rows.size();
    _rows.append(entry);
  }
  [_table reloadData];
  if (!_rows.isEmpty()) [self select:row];
  [self enableButtons];
}

- (void)select:(NSInteger)row {
  row = std::clamp<NSInteger>(row, 0, _rows.size() - 1);
  [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
  [_table scrollRowToVisible:row];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)table { return _rows.size(); }
- (NSView*)tableView:(NSTableView*)table viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
  const auto map = _rows[row].toMap();
  const NSUInteger at = [table.tableColumns indexOfObject:column];
  const bool pressing = self.recording && row == table.selectedRow;
  NSString* value = at == 0 ? map["label"].toString().toNSString() : at == 2 ? map["commandKeys"].toString().toNSString() : pressing ? text("Press keys") : map["keys"].toString().toNSString();
  NSTableCellView* view = cell(table, column, value);
  const bool strong = at == 1 && (pressing || map["changed"].toBool());
  view.textField.font = strong ? [NSFont boldSystemFontOfSize:NSFont.systemFontSize] : [NSFont systemFontOfSize:NSFont.systemFontSize];
  return view;
}
- (void)enableButtons {
  const NSInteger row = _table.selectedRow;
  _change.enabled = _reset.enabled = row >= 0;
  _remove.enabled = row >= 0 && row < _rows.size() && !_rows[row].toMap()["keys"].toString().isEmpty();
}
- (void)tableViewSelectionDidChange:(NSNotification*)notification {
  [self enableButtons];
  if (self.recording) [self stop:@""];
}
- (void)controlTextDidChange:(NSNotification*)notification {
  _message.stringValue = @"";
  [self refresh];
}
- (BOOL)control:(NSControl*)control textView:(NSTextView*)view doCommandBySelector:(SEL)command {
  if (command == @selector(cancelOperation:) && _search.stringValue.length == 0) {
    [self.view.window performClose:nil];
    return YES;
  }
  if (_rows.isEmpty()) return NO;
  if (command == @selector(moveDown:)) [self select:_table.selectedRow + 1];
  else if (command == @selector(moveUp:)) [self select:_table.selectedRow - 1];
  else if (command == @selector(insertNewline:)) [self change];
  else return NO;
  return YES;
}

- (void)change {
  if (_table.selectedRow < 0) return;
  self.recording = YES;
  [self say:text("Press keys")];
  [_table reloadDataForRowIndexes:[NSIndexSet indexSetWithIndex:_table.selectedRow] columnIndexes:[NSIndexSet indexSetWithIndex:1]];
}
- (void)removeShortcut { _settings->removeShortcut([self chosen]); }
- (void)resetShortcut { _settings->resetShortcut([self chosen]); }

- (void)say:(NSString*)message {
  _message.stringValue = message;
  if (message.length == 0) return;
  NSAccessibilityPostNotificationWithUserInfo(self.view.window, NSAccessibilityAnnouncementRequestedNotification,
                                              @{NSAccessibilityAnnouncementKey : message, NSAccessibilityPriorityKey : @(NSAccessibilityPriorityHigh)});
}
- (void)stop:(NSString*)message {
  self.recording = NO;
  [self say:message];
  [self refresh];
}
- (void)record:(NSEvent*)event {
  const int key = qtKey(event);
  if (key == Qt::Key_Escape) return [self stop:@""];
  if (key == 0) return;
  const auto before = _settings->setShortcut([self chosen], key, qtModifiers(event));
  if (before == "refused") return [self say:text("Add ⌘, ⌃ or ⌥")];
  [self stop:before.isEmpty() ? @"" : Preferences::tr("Taken from %1").arg(before).toNSString()];
}
@end

// One tab: labels on the left and controls on the right.
@interface HordPage : NSViewController <NSTextFieldDelegate>
@property(readonly) HordShortcuts* shortcuts;
@end

@interface HordTabs : NSTabViewController
- (void)fit;
@end

@implementation HordPage {
  const Preferences::Page* _page;
  Settings* _settings;
  NSMutableArray* _controls;
  NSGridView* _grid;
  std::unique_ptr<QQuickView> _sample;
  // Whether the number field in use holds something not yet applied.
  BOOL _typed;
}

- (instancetype)initWithPage:(const Preferences::Page*)page settings:(Settings*)settings {
  self = [super initWithNibName:nil bundle:nil];
  _page = page;
  _settings = settings;
  self.title = page->title.toNSString();
  return self;
}

- (void)loadView {
  _controls = [NSMutableArray array];
  NSGridView* grid = [NSGridView gridViewWithNumberOfColumns:2 rows:0];
  _grid = grid;
  grid.rowSpacing = 10;
  grid.columnSpacing = 8;
  grid.rowAlignment = NSGridRowAlignmentFirstBaseline;
  [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
  const bool columns = std::any_of(_page->items.begin(), _page->items.end(), [](const Item& item) {
    return item.kind == Preferences::Choice || item.kind == Preferences::Picker || item.kind == Preferences::Number;
  });
  for (qsizetype i = 0; i < _page->items.size(); ++i) {
    const auto& item = _page->items[i];
    NSString* title = item.title.toNSString();
    NSView* control = nil;
    BOOL wide = NO, named = NO;
    switch (item.kind) {
      case Preferences::Switch:
        control = [NSButton checkboxWithTitle:title target:self action:@selector(switched:)];
        wide = !columns;
        break;
      case Preferences::Button:
        control = [NSButton buttonWithTitle:title target:self action:@selector(pressed:)];
        // Belongs with the list above it.
        wide = i > 0 && _page->items[i - 1].kind == Preferences::List;
        break;
      case Preferences::Choice: {
        NSPopUpButton* choice = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        choice.target = self;
        choice.action = @selector(chose:);
        control = choice;
        named = YES;
        break;
      }
      case Preferences::Picker: {
        control = [[HordPickerButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
        ((NSButton*)control).target = self;
        ((NSButton*)control).action = @selector(pick:);
        named = YES;
        break;
      }
      case Preferences::Number: {
        NSTextField* field = [NSTextField textFieldWithString:@""];
        field.alignment = NSTextAlignmentRight;
        field.delegate = self;
        field.tag = i;
        [field.widthAnchor constraintEqualToConstant:52].active = YES;
        field.accessibilityLabel = title;
        NSStepper* stepper = [NSStepper new];
        stepper.minValue = item.least;
        stepper.maxValue = item.most;
        stepper.increment = item.step;
        stepper.valueWraps = NO;
        stepper.target = self;
        stepper.action = @selector(stepped:);
        stepper.tag = i;
        stepper.accessibilityLabel = title;
        NSStackView* both = stack(NSUserInterfaceLayoutOrientationHorizontal, @[ field, stepper ]);
        both.spacing = 4;
        control = both;
        named = YES;
        break;
      }
      case Preferences::List: {
        HordList* list = [[HordList alloc] initWithItem:&item];
        [self addChildViewController:list];
        control = list.view;
        wide = YES;
        break;
      }
      case Preferences::Preview: {
        // The same drawing as in the terminal, in a Qt view of its own.
        _sample = std::make_unique<QQuickView>();
        _sample->setInitialProperties({{"settings", QVariant::fromValue(_settings)}});
        _sample->setResizeMode(QQuickView::SizeRootObjectToView);
        _sample->loadFromModule("Hord", "CursorSample");
        NSView* sample = (__bridge NSView*)reinterpret_cast<void*>(_sample->winId());
        NSLayoutConstraint* width = [sample.widthAnchor constraintEqualToConstant:0];
        NSLayoutConstraint* height = [sample.heightAnchor constraintEqualToConstant:0];
        [NSLayoutConstraint activateConstraints:@[ width, height ]];
        // Beside its label, with very large text it shows what fits.
        QQuickItem* root = _sample->rootObject();
        const auto fit = [root, width, height] {
          width.constant = std::min<CGFloat>(root->implicitWidth(), 360);
          height.constant = root->implicitHeight();
        };
        fit();
        QObject::connect(root, &QQuickItem::implicitWidthChanged, root, fit);
        QObject::connect(root, &QQuickItem::implicitHeightChanged, root, fit);
        _sample->show();
        control = sample;
        named = YES;
        break;
      }
      case Preferences::Shortcuts: {
        _shortcuts = [[HordShortcuts alloc] initWithSettings:_settings];
        [self addChildViewController:_shortcuts];
        control = _shortcuts.view;
        wide = YES;
        break;
      }
    }
    if ([control isKindOfClass:NSControl.class]) ((NSControl*)control).tag = i;
    if ([control isKindOfClass:NSPopUpButton.class]) [control.widthAnchor constraintGreaterThanOrEqualToConstant:200].active = YES;
    [_controls addObject:control];
    NSView* label = NSGridCell.emptyContentView;
    if (named) {
      label = [NSTextField labelWithString:[title stringByAppendingString:@":"]];
      control.accessibilityTitleUIElement = label;
    }
    NSGridRow* row = [grid addRowWithViews:wide ? @[ control ] : @[ label, control ]];
    if (wide) {
      [row mergeCellsInRange:NSMakeRange(0, 2)];
      [row cellAtIndex:0].xPlacement = NSGridCellPlacementLeading;
      row.rowAlignment = NSGridRowAlignmentNone;
    }
  }
  NSView* view = [NSView new];
  grid.translatesAutoresizingMaskIntoConstraints = NO;
  [view addSubview:grid];
  [NSLayoutConstraint activateConstraints:@[
    [view.widthAnchor constraintEqualToConstant:kWidth],
    [grid.topAnchor constraintEqualToAnchor:view.topAnchor constant:kMargin],
    [grid.bottomAnchor constraintEqualToAnchor:view.bottomAnchor constant:-kMargin],
    [grid.centerXAnchor constraintEqualToAnchor:view.centerXAnchor],
  ]];
  self.view = view;
  [self refresh];
}

- (const Item&)itemOf:(NSControl*)control { return _page->items[control.tag]; }

- (void)refresh {
  if (!_controls) return;
  BOOL resized = NO;
  for (qsizetype i = 0; i < _page->items.size(); ++i) {
    const auto& item = _page->items[i];
    const auto value = item.get ? item.get() : QVariant();
    if (item.applies && [_grid rowAtIndex:i].hidden == item.applies()) {
      [_grid rowAtIndex:i].hidden = !item.applies();
      resized = YES;
    }
    switch (item.kind) {
      case Preferences::Switch: {
        NSButton* button = _controls[i];
        button.title = item.title.toNSString();
        button.state = value.toBool() ? NSControlStateValueOn : NSControlStateValueOff;
        break;
      }
      case Preferences::Choice: {
        NSPopUpButton* choice = _controls[i];
        [choice removeAllItems];
        for (const auto& option : item.options()) {
          [choice addItemWithTitle:option.label.toNSString()];
          choice.lastItem.representedObject = option.value.toNSString();
          choice.lastItem.image = logo(option.icon);
        }
        choice.enabled = choice.numberOfItems > 0;
        [choice selectItemAtIndex:[choice indexOfItemWithRepresentedObject:value.toString().toNSString()]];
        break;
      }
      case Preferences::Picker: {
        NSPopUpButton* picker = _controls[i];
        [picker removeAllItems];
        [picker addItemWithTitle:value.toString().toNSString()];
        break;
      }
      case Preferences::Number: {
        NSStackView* both = _controls[i];
        NSTextField* field = both.arrangedSubviews[0];
        if (!(_typed && field.currentEditor)) field.stringValue = plain(value.toDouble());
        ((NSStepper*)both.arrangedSubviews[1]).doubleValue = value.toDouble();
        break;
      }
      default: break;
    }
  }
  for (id child in self.childViewControllers) {
    if ([child viewIfLoaded]) [child refresh];
  }
  if (resized) [(HordTabs*)self.parentViewController fit];
}

- (void)switched:(NSButton*)sender { [self itemOf:sender].set(sender.state == NSControlStateValueOn); }
- (void)pressed:(NSButton*)sender { [self itemOf:sender].set({}); }
- (void)chose:(NSPopUpButton*)sender { [self itemOf:sender].set(QString::fromNSString(sender.selectedItem.representedObject)); }
- (void)stepped:(NSStepper*)sender { [self itemOf:sender].set(sender.doubleValue); }
- (void)pick:(NSButton*)sender {
  NSPopover* popover = [NSPopover new];
  HordPicker* picker = [[HordPicker alloc] initWithItem:&[self itemOf:sender]];
  picker.popover = popover;
  popover.contentViewController = picker;
  popover.behavior = NSPopoverBehaviorTransient;
  popover.delegate = picker;
  [popover showRelativeToRect:sender.bounds ofView:sender preferredEdge:NSRectEdgeMaxY];
}
- (BOOL)control:(NSControl*)control textView:(NSTextView*)view doCommandBySelector:(SEL)command {
  if (command != @selector(cancelOperation:)) return NO;
  [control abortEditing];
  [self refresh];
  [self.view.window performClose:nil];
  return YES;
}
- (void)controlTextDidChange:(NSNotification*)notification { _typed = YES; }
- (void)controlTextDidEndEditing:(NSNotification*)notification {
  NSTextField* field = notification.object;
  NSNumber* number = [[NSNumberFormatter new] numberFromString:field.stringValue];
  if (std::exchange(_typed, NO) && number) [self itemOf:field].set(number.doubleValue);
  [self refresh];
}
@end

@implementation HordTabs
- (void)tabView:(NSTabView*)view didSelectTabViewItem:(NSTabViewItem*)item {
  [super tabView:view didSelectTabViewItem:item];
  // Only the page on show follows changes.
  [(HordPage*)item.viewController refresh];
  [self fit];
}
// Makes the window as tall as the page, keeping its top edge where it is.
- (void)fit {
  NSWindow* window = self.view.window;
  NSView* page = self.tabViewItems[self.selectedTabViewItemIndex].viewController.view;
  if (!window) return;
  const NSSize size = page.fittingSize;
  NSRect frame = window.frame;
  const CGFloat height = size.height + frame.size.height - window.contentView.frame.size.height;
  frame.origin.y += frame.size.height - height;
  frame.size = NSMakeSize(size.width, height);
  [window setFrame:frame display:YES animate:window.visible && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion];
}
@end

@interface HordSettingsWindow : NSWindow
@end

@implementation HordSettingsWindow
// Keeps a number that is still being typed.
- (void)close {
  [self makeFirstResponder:nil];
  [super close];
}
@end

@interface HordSettings : NSObject
@property HordSettingsWindow* window;
@property HordTabs* tabs;
@end

@implementation HordSettings {
  id _monitor;
}

- (instancetype)initWithPreferences:(Preferences*)preferences {
  self = [super init];
  _tabs = [HordTabs new];
  _tabs.tabStyle = NSTabViewControllerTabStyleToolbar;
  _tabs.transitionOptions = NSViewControllerTransitionNone;
  for (const auto& page : preferences->all()) {
    NSTabViewItem* item = [NSTabViewItem tabViewItemWithViewController:[[HordPage alloc] initWithPage:&page settings:preferences->settings()]];
    item.identifier = page.id.toNSString();
    item.label = page.title.toNSString();
    item.image = [NSImage imageWithSystemSymbolName:@(page.symbol) accessibilityDescription:nil];
    [_tabs addTabViewItem:item];
  }
  _window = [HordSettingsWindow windowWithContentViewController:_tabs];
  _window.styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable;
  _window.toolbarStyle = NSWindowToolbarStylePreference;
  _window.releasedWhenClosed = NO;
  _window.identifier = @"settings";
  [_tabs fit];
  [_window center];
  __weak HordSettings* weak = self;
  _monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* event) { return [weak filter:event]; }];
  return self;
}

- (void)end {
  [NSEvent removeMonitor:_monitor];
  [_window close];
}

- (HordPage*)page { return (HordPage*)_tabs.tabViewItems[_tabs.selectedTabViewItemIndex].viewController; }

- (BOOL)isKey {
  NSWindow* key = NSApp.keyWindow;
  return key && (key == _window || key.sheetParent == _window || key.parentWindow == _window);
}

// Takes the keys for a new shortcut before a menu can act on them, closes the
// window, and adds the editing shortcuts that Hord's Edit menu has no use for.
- (NSEvent*)filter:(NSEvent*)event {
  if (!self.isKey) return event;
  HordShortcuts* shortcuts = self.page.shortcuts;
  if (shortcuts.recording) {
    [shortcuts record:event];
    return nil;
  }
  const auto held = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption);
  const BOOL typing = [NSApp.keyWindow.firstResponder isKindOfClass:NSText.class];
  NSString* key = event.charactersIgnoringModifiers;
  const BOOL closes = held == NSEventModifierFlagCommand ? [key isEqualToString:@"w"] : held == 0 && !typing && qtKey(event) == Qt::Key_Escape;
  if (closes && NSApp.keyWindow == _window) {
    [_window performClose:nil];
    return nil;
  }
  if (!typing || held != NSEventModifierFlagCommand) return event;
  NSDictionary<NSString*, NSString*>* actions = @{@"a" : @"selectAll:", @"x" : @"cut:", @"c" : @"copy:", @"v" : @"paste:", @"z" : @"undo:", @"Z" : @"redo:"};
  NSString* action = actions[key];
  return action && [NSApp sendAction:NSSelectorFromString(action) to:nil from:self] ? nil : event;
}

- (void)show:(NSString*)page {
  const NSInteger at = [_tabs.tabView indexOfTabViewItemWithIdentifier:page];
  if (at != NSNotFound) _tabs.selectedTabViewItemIndex = at;
  [_window makeKeyAndOrderFront:nil];
  if ([page isEqualToString:@"keyboard"]) [self.page.shortcuts focus];
}
@end

static HordSettings* native(void* window) { return (__bridge HordSettings*)window; }

Preferences::~Preferences() {
  if (!window_) return;
  [native(window_) end];
  CFRelease(window_);
}

bool Preferences::show(const QString& page) {
  // Qt can also draw without a screen, as it does in the tests.
  if (![NSApp isKindOfClass:NSApplication.class] || NSScreen.screens.count == 0 || qgetenv("QT_QPA_PLATFORM") == "offscreen") return false;
  if (!window_) {
    window_ = const_cast<void*>(CFBridgingRetain([[HordSettings alloc] initWithPreferences:this]));
    connect(this, &Preferences::changed, this, [this] {
      if (native(window_).window.visible) [native(window_).page refresh];
    });
  }
  HordSettings* settings = native(window_);
  if (!settings.window.visible) [settings.page refresh];
  [settings show:page.toNSString()];
  return true;
}

bool Preferences::takes(const QString& action) {
  if (!window_ || !native(window_).isKey) return false;
  if (action == "close-terminal") [native(window_).window performClose:nil];
  else if (action == "copy" || action == "paste") [NSApp sendAction:NSSelectorFromString((action + ":").toNSString()) to:nil from:nil];
  else return false;
  return true;
}
