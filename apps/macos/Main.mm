#import "Window.h"

@interface ELApp : NSObject <NSApplicationDelegate>
@end

@implementation ELApp {
    NSWindow* _window;
    ELWindow* _page;
}

- (NSMenu*)addMenu:(NSString*)name {
    NSMenuItem* item = [NSApp.mainMenu addItemWithTitle:name action:nil keyEquivalent:@""];
    item.submenu = [[NSMenu alloc] initWithTitle:name];
    return item.submenu;
}

- (void)applicationWillFinishLaunching:(NSNotification*)note {
    NSBundle* bundle = NSBundle.mainBundle;
    NSRect size = NSMakeRect(0, 0, 568, 464);
    _window =
        [[NSWindow alloc] initWithContentRect:size
                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable |
                                              NSWindowStyleMaskFullSizeContentView
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    _window.title = @"EPUBLint";
    _window.titlebarAppearsTransparent = YES;
    _window.titleVisibility = NSWindowTitleHidden;
    _window.releasedWhenClosed = NO;
    _window.contentMinSize = NSMakeSize(496, 426);
    _window.restorable = NO;
    NSImage* art = [[NSImage alloc] initWithContentsOfURL:[bundle URLForResource:@"books"
                                                                   withExtension:@"svg"]];
    _page = [[ELWindow alloc] initWithFrame:size art:art];
    _window.contentView = _page;
    [_window center];

    NSApp.mainMenu = [NSMenu new];
    NSMenu* app = [self addMenu:@"EPUBLint"];
    [app addItemWithTitle:@"About EPUBLint"
                   action:@selector(orderFrontStandardAboutPanel:)
            keyEquivalent:@""];
    [app addItemWithTitle:@"Licenses" action:@selector(licenses:) keyEquivalent:@""].target = self;
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:@"Hide EPUBLint" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItemWithTitle:@"Quit EPUBLint" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu* file = [self addMenu:@"File"];
    [file addItemWithTitle:@"Open EPUB…" action:@selector(choose:) keyEquivalent:@"o"].target = _page;
    [file addItemWithTitle:@"Check Another Book" action:@selector(startOver:) keyEquivalent:@"n"].target =
        _page;
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Save Report…" action:@selector(saveText:) keyEquivalent:@"s"].target = _page;
    [file addItemWithTitle:@"Save JSON…" action:@selector(saveJSON:) keyEquivalent:@"S"].target = _page;
    [file addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    NSMenu* edit = [self addMenu:@"Edit"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Copy Report" action:@selector(copyReport:) keyEquivalent:@"C"].target = _page;
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
}

- (void)licenses:(id)sender {
    NSURL* url = [NSBundle.mainBundle URLForResource:@"THIRD_PARTY" withExtension:@"md"];
    if (url) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ url ]];
}

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)application:(NSApplication*)app openURLs:(NSArray<NSURL*>*)urls {
    // A new request from Finder supersedes a pending file picker. A
    // cancelled save panel cannot accidentally write the next book’s report.
    if (_window.attachedSheet) [_window endSheet:_window.attachedSheet returnCode:NSModalResponseCancel];
    [_window makeKeyAndOrderFront:nil];
    [_page openURLs:urls];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
    return YES;
}

@end

int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        __attribute__((objc_precise_lifetime)) ELApp* app = [ELApp new];
        NSApp.delegate = app;
        [NSApp run];
    }
    return 0;
}
