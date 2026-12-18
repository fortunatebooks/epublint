#import "Window.h"
#include <epublint/epublint.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <mach/mach.h>
#include <sys/resource.h>
#include <cstdio>

#define REQUIRE(condition)                                                                                 \
    do {                                                                                                   \
        if (!(condition)) {                                                                                \
            fprintf(stderr, "Failure at line %d: %s\n", __LINE__, #condition);                             \
            exit(1);                                                                                       \
        }                                                                                                  \
    } while (false)

// Exercise the real pasteboard reader without touching the system clipboard.
@interface TestDrop : NSObject
@property NSPasteboard* draggingPasteboard;
@property NSDragOperation draggingSourceOperationMask;
@end
@implementation TestDrop
@end

@interface TestHost : NSWindow
@property(strong) NSWindow* mockSheet;
@end
@implementation TestHost

- (NSWindow*)attachedSheet {
    return _mockSheet ? _mockSheet : [super attachedSheet];
}

@end

// Capture validation notices without showing a modal sheet in tests.
@interface TestWindow : ELWindow
@property(copy) NSString* notice;
@end
@implementation TestWindow

- (void)notice:(NSString*)message detail:(NSString*)detail {
    _notice = message;
}

@end

static void snapshot(ELWindow* page, NSString* key) {
    [page layoutSubtreeIfNeeded];
    NSString* dir = NSProcessInfo.processInfo.environment[@"EPUBLINT_GUI_SNAPSHOTS"];
    if (!dir) return;
    NSString* path = [dir stringByAppendingPathComponent:[key stringByAppendingPathExtension:@"png"]];
    NSBitmapImageRep* bitmap = [page bitmapImageRepForCachingDisplayInRect:page.bounds];
    [page cacheDisplayInRect:page.bounds toBitmapImageRep:bitmap];
    NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    REQUIRE([png writeToFile:path atomically:YES]);
}

static void waitForResult(ELWindow* page) {
    NSDate* end = [NSDate dateWithTimeIntervalSinceNow:6];
    while (page.screen == ELWorking && end.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:end];
    REQUIRE(page.screen == ELResults);
}

static double footprint() {
    task_vm_info_data_t info{};
    mach_msg_type_number_t size = TASK_VM_INFO_COUNT;
    REQUIRE(task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &size) == KERN_SUCCESS);
    return info.phys_footprint / 1048576.0;
}

// A local diagnostic, never used by a release app. Compare the same file
// and the same stateless validation call, with and without the UI dispatch.
static void benchmark(ELWindow* page, NSURL* url) {
    using namespace std::chrono;
    auto measure = [](auto fn) {
        auto start = steady_clock::now();
        fn();
        return duration<double, std::milli>(steady_clock::now() - start).count();
    };
    auto native = [&] {
        epublint_report* report = epublint_validate_file(nullptr, url.fileSystemRepresentation);
        REQUIRE(report && epublint_status(report) == EPUBLINT_OK);
        epublint_report_free(report);
    };
    auto window = [&] {
        REQUIRE([page openURLs:@[ url ]]);
        waitForResult(page);
        [page layoutSubtreeIfNeeded];
        REQUIRE([page.verdict isEqual:@"Valid EPUB"]);
        REQUIRE(![page.reportText containsString:@"(null)"]);
    };
    [page layoutSubtreeIfNeeded];
    double initial = footprint();
    native();
    window();
    std::array<double, 51> direct{}, gui{};
    for (size_t i = 0; i < direct.size(); ++i) {
        @autoreleasepool {
            if (i % 2) direct[i] = measure(native);
            gui[i] = measure(window);
            if (!(i % 2)) direct[i] = measure(native);
        }
    }
    double final = footprint();
    std::sort(direct.begin(), direct.end());
    std::sort(gui.begin(), gui.end());
    struct rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    printf(
        "Median of 51 checks in ms, native %.3f and AppKit through layout %.3f. Harness peak RSS %.2f MiB.\n",
        direct[25], gui[25], usage.ru_maxrss / 1048576.0);
    printf("Harness physical footprint in MiB, ready %.2f and after checks %.2f.\n", initial, final);
}

int main(int argc, char** argv) {
    @autoreleasepool {
        REQUIRE(argc == 3);
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        [NSApp finishLaunching];
        NSURL* folder = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]] isDirectory:YES];
        NSImage* art = [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:argv[2]]];
        REQUIRE(art && art.valid);
        NSRect size = NSMakeRect(0, 0, 568, 464);
        TestHost* window = [[TestHost alloc] initWithContentRect:size
                                                       styleMask:NSWindowStyleMaskBorderless
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        TestWindow* page = [[TestWindow alloc] initWithFrame:size art:art];
        window.contentView = page;
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        REQUIRE(page.screen == ELStart);
        if (NSProcessInfo.processInfo.environment[@"EPUBLINT_MAC_BENCH"]) {
            benchmark(page, [folder URLByAppendingPathComponent:@"Novel.epub"]);
            return 0;
        }
        snapshot(page, @"start");
        NSButton* audit = nil;
        for (NSView* v in page.subviews) {
            if ([v isKindOfClass:NSButton.class] &&
                [[(NSButton*)v title] hasPrefix:@"Include accessibility"])
                audit = (NSButton*)v;
        }
        REQUIRE(audit);
        TestDrop* drop = [TestDrop new];
        drop.draggingPasteboard = NSPasteboard.pasteboardWithUniqueName;
        drop.draggingSourceOperationMask = NSDragOperationCopy;
        auto load = ^(NSString* name) {
          [drop.draggingPasteboard clearContents];
          NSURL* url = [folder URLByAppendingPathComponent:name];
          REQUIRE([drop.draggingPasteboard writeObjects:@[ url ]]);
          return [page draggingEntered:(id)drop];
        };
        REQUIRE(load(@"A Small Book.txt") == NSDragOperationNone);
        REQUIRE(load(@"Unpacked.epub") == NSDragOperationCopy);
        REQUIRE(![page performDragOperation:(id)drop]);
        REQUIRE([page.notice containsString:@"folder"]);
        REQUIRE(page.screen == ELStart);
        REQUIRE(load(@"The Paper Lantern.epub") == NSDragOperationCopy);
        REQUIRE([page performDragOperation:(id)drop]);
        NSMenuItem* save = [[NSMenuItem alloc] initWithTitle:@"Save"
                                                      action:@selector(saveText:)
                                               keyEquivalent:@"s"];
        REQUIRE(![page validateMenuItem:save]);
        REQUIRE(page.screen == ELWorking);
        REQUIRE([page draggingEntered:(id)drop] == NSDragOperationNone);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Invalid EPUB"]);
        REQUIRE([page.reportText containsString:@"RSC-012"] && [page.reportText containsString:@"start"]);
        NSDictionary* report = [NSJSONSerialization JSONObjectWithData:page.reportJSON options:0 error:nil];
        REQUIRE([report[@"checker"][@"nError"] integerValue] == 1);
        REQUIRE([page validateMenuItem:save]);
        window.mockSheet = [NSPanel new];
        REQUIRE(![page validateMenuItem:save]);
        REQUIRE([page draggingUpdated:(id)drop] == NSDragOperationNone);
        REQUIRE(![page performDragOperation:(id)drop]);
        [page startOver:nil];
        REQUIRE(page.screen == ELResults);
        window.mockSheet = nil;
        REQUIRE([page validateMenuItem:save]);
        [page selectAll:nil];
        REQUIRE([window.firstResponder isKindOfClass:NSTextView.class]);
        REQUIRE(((NSTextView*)window.firstResponder).selectedRange.length > 0);
        [(NSTextView*)window.firstResponder setSelectedRange:NSMakeRange(0, 0)];
        snapshot(page, @"broken");
        REQUIRE(load(@"A Small Book.epub") == NSDragOperationCopy);
        REQUIRE([page performDragOperation:(id)drop]);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Valid EPUB"]);
        REQUIRE(![page.reportText containsString:@"RSC-012"]);
        snapshot(page, @"valid");
        REQUIRE([page openURLs:@[ [folder URLByAppendingPathComponent:@"Repeated.epub"] ]]);
        waitForResult(page);
        REQUIRE([page.reportText containsString:@"1100 errors"]);
        REQUIRE([page.reportText containsString:@"Showing a sample"]);
        REQUIRE([page.verdict isEqual:@"Invalid EPUB"]);
        [page startOver:nil];
        REQUIRE(!page.reportJSON && !page.reportText);
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        [window setContentSize:NSMakeSize(496, 426)];
        snapshot(page, @"compact");
        audit.state = NSControlStateValueOn;
        REQUIRE([page openURLs:@[ [folder URLByAppendingPathComponent:@"Access.epub"] ]]);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Accessibility errors"]);
        REQUIRE([page.reportText containsString:@"A11Y-001"]);
        snapshot(page, @"audit");
        audit.state = NSControlStateValueOff;
        REQUIRE([page openURLs:@[ [folder URLByAppendingPathComponent:@"Encrypted.epub"] ]]);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Check incomplete"]);
        REQUIRE([page.reportText containsString:@"RSC-004"]);
        REQUIRE([page openURLs:@[ [folder URLByAppendingPathComponent:@"Damaged.epub"] ]]);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Check incomplete"]);
        snapshot(page, @"incomplete");
        REQUIRE([page openURLs:@[ [folder URLByAppendingPathComponent:@"Absent.epub"] ]]);
        waitForResult(page);
        REQUIRE([page.verdict isEqual:@"Couldn’t check this book"]);
        [drop.draggingPasteboard releaseGlobally];
    }
    return 0;
}
