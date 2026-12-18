#import "Window.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <epublint/epublint.h>
#include <cstring>
#include <sys/stat.h>

// Use a consistent action color whether or not the window is key. The native
// button still handles keyboard navigation, activation and accessibility.
@interface ELAction : NSButton
@end

@implementation ELAction

- (void)drawRect:(NSRect)dirty {
    NSRect capsule = NSInsetRect(self.bounds, 2, 2);
    NSBezierPath* path = [NSBezierPath bezierPathWithRoundedRect:capsule xRadius:10 yRadius:10];
    NSColor* fill = self.highlighted ? [NSColor colorWithSRGBRed:0.025 green:0.26 blue:0.23 alpha:1]
                                     : [NSColor colorWithSRGBRed:0.018 green:0.38 blue:0.33 alpha:1];
    [fill setFill];
    [path fill];
    NSDictionary* style = @{
        NSFontAttributeName : [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold],
        NSForegroundColorAttributeName : NSColor.whiteColor
    };
    NSSize size = [self.title sizeWithAttributes:style];
    [self.title drawAtPoint:NSMakePoint(round(NSMidX(self.bounds) - size.width / 2),
                                        round(NSMidY(self.bounds) - size.height / 2))
             withAttributes:style];
}

- (void)drawFocusRingMask {
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 2, 2) xRadius:10 yRadius:10] fill];
}

@end

@interface ELLink : NSButton
@end

@implementation ELLink

- (void)resetCursorRects {
    [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor];
}

@end

namespace {
NSColor* rgb(unsigned c) {
    return [NSColor colorWithSRGBRed:(c >> 16) / 255.0
                               green:(c >> 8 & 255) / 255.0
                                blue:(c & 255) / 255.0
                               alpha:1];
}

NSColor* color(unsigned light, unsigned dark) {
    return
        [NSColor colorWithName:nil
               dynamicProvider:^NSColor*(NSAppearance* appearance) {
                 auto style = [appearance
                     bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
                 return rgb([style isEqual:NSAppearanceNameDarkAqua] ? dark : light);
               }];
}

NSColor* ink() {
    static NSColor* tone = color(0x183431, 0xf2f8f5);
    return tone;
}

NSColor* quiet() {
    static NSColor* tone = color(0x506561, 0xb7c9c4);
    return tone;
}

NSColor* teal() {
    static NSColor* tone = color(0x056259, 0x84ddc4);
    return tone;
}

NSColor* paper() {
    static NSColor* tone = color(0xfcfbf7, 0x182724);
    return tone;
}

NSColor* danger() {
    static NSColor* tone = color(0xa63528, 0xffaba0);
    return tone;
}

NSColor* amber() {
    static NSColor* tone = color(0x8b5109, 0xffcb83);
    return tone;
}

NSFont* font(CGFloat size, NSFontWeight weight = NSFontWeightRegular) {
    return [NSFont systemFontOfSize:size weight:weight];
}

NSFont* titleFont(CGFloat size) {
    NSFont* face = [NSFont fontWithName:@"Georgia-Bold" size:size];
    return face ? face : font(size, NSFontWeightBold);
}

// Keep right-to-left prose readable and prevent a filename or message from
// injecting new lines or overriding the direction of the surrounding report.
NSString* display(NSString* text) {
    static NSCharacterSet* controls;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      NSMutableCharacterSet* set = [NSMutableCharacterSet new];
      [set addCharactersInRange:NSMakeRange(0, 32)];
      [set addCharactersInRange:NSMakeRange(127, 33)];
      [set addCharactersInString:
               @"\u061c\u200e\u200f\u2028\u2029\u202a\u202b\u202c\u202d\u202e\u2066\u2067\u2068\u2069"];
      controls = set;
    });
    if (!text) return @"";
    return [[text componentsSeparatedByCharactersInSet:controls] componentsJoinedByString:@" "];
}

NSString* string(const char* s) {
    return display(s ? [NSString stringWithUTF8String:s] : nil);
}

NSString* countText(NSUInteger n, NSString* word) {
    return [NSString stringWithFormat:@"%lu %@%@", (unsigned long)n, word, n == 1 ? @"" : @"s"];
}

NSTextField* label(NSString* text, NSFont* face, NSColor* tone) {
    NSTextField* v = [NSTextField labelWithString:text];
    v.font = face;
    v.textColor = tone;
    v.alignment = NSTextAlignmentCenter;
    v.lineBreakMode = NSLineBreakByTruncatingTail;
    return v;
}

NSButton* button(NSString* text, id target, SEL action, bool primary = false) {
    NSButton* b = primary ? [[ELAction alloc] initWithFrame:NSZeroRect] : [NSButton new];
    b.title = text;
    b.target = target;
    b.action = action;
    [b setButtonType:NSButtonTypeMomentaryPushIn];
    b.bezelStyle = NSBezelStyleRounded;
    b.controlSize = NSControlSizeLarge;
    if (primary) {
        b.bordered = NO;
        b.focusRingType = NSFocusRingTypeExterior;
    }
    return b;
}

void position(NSView* v, CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
    v.frame = NSMakeRect(round(x), round(y), round(w), round(h));
}

void append(NSMutableAttributedString* out, NSString* text, NSFont* face, NSColor* tone, CGFloat gap) {
    NSMutableParagraphStyle* style = [NSMutableParagraphStyle new];
    style.paragraphSpacing = gap;
    style.lineSpacing = 2;
    style.lineBreakMode = NSLineBreakByWordWrapping;
    [out appendAttributedString:[[NSAttributedString alloc]
                                    initWithString:[text stringByAppendingString:@"\n"]
                                        attributes:@{
                                            NSFontAttributeName : face,
                                            NSForegroundColorAttributeName : tone,
                                            NSParagraphStyleAttributeName : style
                                        }]];
}
} // namespace

// Only one native report is retained. The input file is closed before the UI
// sees the result. Serialization is deferred until an author requests JSON.
@interface ELReport : NSObject
@property(nonatomic, readonly) epublint_report* handle;
@property(nonatomic, readonly) NSURL* url;
@property(nonatomic, readonly) BOOL audit;
@property(nonatomic, readonly) NSString* verdict;
@property(nonatomic, readonly) NSString* summary;
@property(nonatomic, readonly) NSColor* tone;
@property(nonatomic, readonly) NSString* symbol;
- (instancetype)initWithURL:(NSURL*)url audit:(BOOL)audit;
- (NSData*)json;
- (NSAttributedString*)findings;
@end

@implementation ELReport {
    BOOL _truncated;
}

- (instancetype)initWithURL:(NSURL*)url audit:(BOOL)audit {
    if (!(self = [super init])) return nil;
    _url = url;
    _audit = audit;
    _handle = epublint_validate_file_ex(nullptr, url.fileSystemRepresentation,
                                        audit ? EPUBLINT_ACCESSIBILITY : 0);
    NSUInteger fatal = 0, errors = 0, warnings = 0, review = 0, auditErrors = 0;
    epublint_finding f{};
    size_t size = epublint_count(_handle);
    for (size_t i = 0; i < size && epublint_get(_handle, i, &f); ++i) {
        if (!strcmp(f.severity, "FATAL"))
            ++fatal;
        else if (!strcmp(f.severity, "ERROR")) {
            ++errors;
            if (!strncmp(f.code, "A11Y-", 5)) ++auditErrors;
        } else if (!strcmp(f.severity, "WARNING"))
            ++warnings;
        else
            ++review;
    }
    // When a report might have been sampled, display the uncapped totals.
    BOOL countsOK = YES;
    if (size >= 1000) {
        NSData* data = self.json;
        NSDictionary* root = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        NSDictionary* counts = root[@"checker"];
        countsOK = counts != nil;
        _truncated = [counts[@"messagesTruncated"] boolValue];
        fatal = [counts[@"nFatal"] unsignedIntegerValue];
        errors = [counts[@"nError"] unsignedIntegerValue];
        warnings = [counts[@"nWarning"] unsignedIntegerValue];
        review = [counts[@"nReview"] unsignedIntegerValue];
        auditErrors = [counts[@"nAccessibilityError"] unsignedIntegerValue];
    }
    int status = epublint_status(_handle);
    _tone = danger();
    _symbol = @"xmark.circle.fill";
    if (!countsOK || status == EPUBLINT_FAILURE) {
        _verdict = @"Couldn’t check this book";
        _summary = @"Check that the file is readable, then try again.";
        return self;
    }
    if (fatal) {
        _verdict = @"Check incomplete";
        _symbol = @"exclamationmark.triangle.fill";
    } else if (errors && errors == auditErrors) {
        _verdict = @"Accessibility errors";
    } else if (status == EPUBLINT_INVALID) {
        _verdict = @"Invalid EPUB";
    } else {
        _tone = warnings ? amber() : teal();
        _symbol = warnings ? @"exclamationmark.circle.fill" : @"checkmark.circle.fill";
        _verdict = warnings ? @"Valid with warnings" : @"Valid EPUB";
    }
    NSMutableArray<NSString*>* counts = [NSMutableArray array];
    if (errors || fatal) [counts addObject:countText(errors + fatal, @"error")];
    if (warnings) [counts addObject:countText(warnings, @"warning")];
    if (review) [counts addObject:[NSString stringWithFormat:@"%lu for review", (unsigned long)review]];
    if (_truncated) [counts addObject:@"Showing a sample"];
    _summary =
        counts.count ? [counts componentsJoinedByString:@"   ·   "] : @"No errors or warnings found.";
    return self;
}

- (void)dealloc {
    epublint_report_free(_handle);
}

- (NSData*)json {
    const char* bytes = _handle ? epublint_json(_handle) : nullptr;
    return bytes ? [NSData dataWithBytes:bytes length:strlen(bytes)] : nil;
}

- (NSAttributedString*)findings {
    NSMutableAttributedString* out = [NSMutableAttributedString new];
    if (_audit && epublint_status(_handle) != EPUBLINT_FAILURE) {
        NSString* lead =
            [_verdict isEqual:@"Accessibility errors"]
                ? @"The EPUB checks passed. Review the accessibility findings below."
                : @"Accessibility checks included. Check contrast, reading order and descriptions by hand.";
        append(out, lead, font(13), quiet(), 14);
    }
    NSString* preferred = NSLocale.preferredLanguages.firstObject;
    NSString* language = [[preferred.lowercaseString
        componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"-_"]]
        firstObject];
    epublint_finding f{};
    for (size_t i = 0; epublint_get(_handle, i, &f); ++i) {
        bool warning = !strcmp(f.severity, "WARNING"), question = !strcmp(f.severity, "REVIEW");
        NSColor* tone = warning ? amber() : question ? teal() : danger();
        NSString* level =
            !strcmp(f.severity, "FATAL") ? @"Fatal error" : [string(f.severity) capitalizedString];
        NSString* heading = [NSString stringWithFormat:@"%@    %@", level, string(f.code)];
        append(out, heading, font(12, NSFontWeightBold), tone, 3);
        append(out, string(f.message), font(14, NSFontWeightMedium), ink(), 4);
        epublint_detail detail{};
        if (epublint_get_detail(_handle, i, &detail, sizeof detail)) {
            if (*detail.suggestion) {
                NSString* prefix = *detail.target_id ? @"Possible ID" : @"Possible path";
                append(out, [NSString stringWithFormat:@"%@   %@", prefix, string(detail.suggestion)],
                       font(13, NSFontWeightMedium), teal(), 4);
            }
            const char* tip = epublint_advice(f.code, language.UTF8String);
            if (tip || *detail.help) append(out, string(tip ? tip : detail.help), font(13), quiet(), 4);
        }
        NSMutableString* where = [string(f.path) mutableCopy];
        if (f.line) [where appendFormat:@"   ·   line %u", f.line];
        if (f.column) [where appendFormat:@", column %u", f.column];
        append(out, where, [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular], quiet(), 19);
    }
    return out;
}

@end

@implementation ELWindow {
    ELReport* _result;
    ELScreen _visible;
    NSUInteger _generation;
    NSRect _dropRect;
    BOOL _hover;
    NSImageView *_art, *_statusIcon;
    NSTextField *_brand, *_title, *_caption, *_privacy, *_name, *_promotion;
    NSButton *_choose, *_audit, *_reset, *_copy, *_save, *_studio;
    NSScrollView* _scroll;
    NSTextView* _text;
    NSProgressIndicator* _spinner;
}

- (instancetype)initWithFrame:(NSRect)frame art:(NSImage*)art {
    if (!(self = [super initWithFrame:frame])) return nil;
    _brand = label(@"EPUBLint", titleFont(17), ink());
    _art = [NSImageView imageViewWithImage:art ? art : NSApp.applicationIconImage];
    _art.imageScaling = NSImageScaleProportionallyUpOrDown;
    _art.accessibilityElement = NO;
    _statusIcon = [NSImageView new];
    _statusIcon.imageScaling = NSImageScaleProportionallyUpOrDown;
    _statusIcon.accessibilityElement = NO;
    _title = label(@"", titleFont(27), ink());
    _caption = label(@"", font(13), quiet());
    _name = label(@"", font(13, NSFontWeightMedium), quiet());
    _name.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _choose = button(@"Choose an EPUB…", self, @selector(choose:), true);
    _audit = [NSButton checkboxWithTitle:@"Include accessibility checks" target:nil action:nil];
    _audit.toolTip =
        @"Adds checks for descriptions, language, headings and more. Some findings need human review.";
    _privacy = label(@"Checked on this Mac. Your book stays on your device.", font(12), quiet());
    _reset = button(@"Check another", self, @selector(startOver:), true);
    _copy = button(@"Copy report", self, @selector(copyReport:));
    _save = button(@"Save report…", self, @selector(saveText:));
    _promotion = label(@"Writing, publishing, or marketing a book? Try", font(11), quiet());
    _promotion.alignment = NSTextAlignmentRight;
    _studio = [ELLink new];
    _studio.title = @"bookshiftstudio.com";
    _studio.target = self;
    _studio.action = @selector(visit:);
    _studio.bordered = NO;
    _studio.font = font(11, NSFontWeightSemibold);
    _studio.contentTintColor = teal();
    _studio.toolTip = @"Visit https://bookshiftstudio.com in your browser";
    _studio.accessibilityRole = NSAccessibilityLinkRole;
    _spinner = [NSProgressIndicator new];
    _spinner.style = NSProgressIndicatorStyleSpinning;
    _spinner.controlSize = NSControlSizeLarge;
    for (NSView* view in @[
             _brand, _art, _statusIcon, _name, _title, _caption, _choose, _audit, _privacy, _reset, _copy,
             _save, _spinner, _promotion, _studio
         ])
        [self addSubview:view];
    [self registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    [self startOver:nil];
    return self;
}

// Most valid books never need the text system or a scrolling report.
- (void)prepareFindings {
    if (_scroll) return;
    _scroll = [NSTextView scrollableTextView];
    _scroll.drawsBackground = NO;
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = YES;
    _text = (NSTextView*)_scroll.documentView;
    _text.drawsBackground = NO;
    _text.editable = NO;
    _text.selectable = YES;
    [_text unregisterDraggedTypes];
    _text.richText = YES;
    _text.automaticLinkDetectionEnabled = NO;
    _text.textContainerInset = NSMakeSize(9, 14);
    _text.accessibilityLabel = @"Findings";
    [self addSubview:_scroll];
}

- (BOOL)isFlipped {
    return YES;
}

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (void)changeScreen:(ELScreen)state {
    _visible = _screen = state;
    _copy.title = @"Copy report";
    BOOL initial = state == ELStart, done = state == ELResults;
    _art.hidden = _choose.hidden = _audit.hidden = !initial;
    _reset.hidden = _statusIcon.hidden = !done;
    _privacy.hidden = done && _text.string.length;
    _copy.hidden = _save.hidden = !done || !_result.handle;
    _scroll.hidden = !done || !_text.string.length;
    _spinner.hidden = state != ELWorking;
    _name.hidden = initial;
    _choose.keyEquivalent = initial ? @"\r" : @"";
    _reset.keyEquivalent = done ? @"\r" : @"";
    _hover = NO;
    if (state == ELWorking)
        [_spinner startAnimation:nil];
    else
        [_spinner stopAnimation:nil];
    self.needsLayout = YES;
    self.needsDisplay = YES;
    [self.window makeFirstResponder:self];
    if (self.window) {
        NSAccessibilityPostNotificationWithUserInfo(
            self, NSAccessibilityAnnouncementRequestedNotification, @{
                NSAccessibilityAnnouncementKey :
                    [_title.stringValue stringByAppendingFormat:@". %@", _caption.stringValue],
                NSAccessibilityPriorityKey : @(NSAccessibilityPriorityHigh)
            });
    }
}

- (void)startOver:(id)sender {
    if (self.window.attachedSheet || _screen == ELWorking) return;
    _result = nil;
    _text.string = @"";
    _name.stringValue = @"";
    _title.stringValue = @"Drop your EPUB here";
    _title.textColor = ink();
    _caption.stringValue = @"Find broken links, markup errors and packaging issues.";
    [self changeScreen:ELStart];
}

- (void)layout {
    [super layout];
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds), mid = w / 2;
    position(_brand, mid - 90, 11, 180, 25);
    CGFloat promo =
        ceil([_promotion.stringValue sizeWithAttributes:@{NSFontAttributeName : _promotion.font}].width) +
        14;
    CGFloat link = ceil(_studio.intrinsicContentSize.width) + 4;
    CGFloat left = (w - promo - link - 2) / 2;
    position(_promotion, left, h - 29, promo, 18);
    position(_studio, left + promo, h - 33, link, 23);
    position(_privacy, 20, h - 69, w - 40, 19);
    _dropRect = NSMakeRect(24, 53, w - 48, h - 171);
    CGFloat center = NSMidY(_dropRect);
    _title.alignment = _caption.alignment = _name.alignment = NSTextAlignmentCenter;
    _title.font = titleFont(26);
    if (_visible == ELStart) {
        position(_art, mid - 85, center - 116, 170, 100);
        position(_title, 26, center - 5, w - 52, 35);
        position(_caption, 26, center + 34, w - 52, 22);
        position(_choose, mid - 95, center + 71, 190, 40);
        [_audit sizeToFit];
        position(_audit, mid - NSWidth(_audit.frame) / 2, h - 101, NSWidth(_audit.frame), 22);
    } else if (_visible == ELWorking) {
        position(_spinner, mid - 16, center - 31, 32, 32);
        position(_title, 24, center + 15, w - 48, 35);
        position(_name, 24, center + 58, w - 48, 20);
        position(_caption, 24, center + 85, w - 48, 20);
    } else {
        if (!_scroll || _scroll.hidden) {
            position(_statusIcon, mid - 32, center - 67, 64, 64);
            position(_title, 26, center + 13, w - 52, 37);
            position(_name, 26, center + 57, w - 52, 20);
            position(_caption, 26, center + 83, w - 52, 22);
            position(_privacy, 18, h - 136, w - 36, 22);
        } else {
            _title.alignment = _name.alignment = _caption.alignment = NSTextAlignmentLeft;
            _title.font = titleFont(23);
            position(_statusIcon, 27, 61, 42, 42);
            position(_title, 81, 53, w - 100, 32);
            position(_name, 81, 85, w - 119, 19);
            position(_caption, 28, 113, w - 56, 21);
            position(_scroll, 23, 144, w - 46, h - 255);
        }
        position(_copy, 20, h - 96, 122, 39);
        position(_save, 145, h - 96, 132, 39);
        position(_reset, w - 174, h - 96, 154, 39);
    }
}

- (void)drawRect:(NSRect)dirty {
    [paper() setFill];
    NSRectFill(self.bounds);
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    [color(0xd6e0dc, 0x38504c) setFill];
    NSRectFill(NSMakeRect(23, h - 40, w - 46, 1));
    if (_visible == ELStart) {
        NSBezierPath* drop = [NSBezierPath bezierPathWithRoundedRect:_dropRect xRadius:18 yRadius:18];
        [(_hover ? color(0xdaeee5, 0x234b42) : color(0xeff7f2, 0x1e3530)) setFill];
        [drop fill];
        if (!_hover) {
            CGFloat pattern[] = {6, 5};
            [drop setLineDash:pattern count:2 phase:0];
        }
        drop.lineWidth = _hover ? 3 : 1.5;
        [(_hover ? teal() : color(0x83afa2, 0x5e9a8d)) setStroke];
        [drop stroke];
    } else if (_scroll && !_scroll.hidden) {
        NSBezierPath* panel = [NSBezierPath bezierPathWithRoundedRect:_scroll.frame xRadius:10 yRadius:10];
        [color(0xffffff, 0x213430) setFill];
        [panel fill];
        [color(0xd7e2dc, 0x415952) setStroke];
        [panel stroke];
    }
    if (_hover && _visible != ELStart) {
        NSBezierPath* border = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 5, 5)
                                                               xRadius:12
                                                               yRadius:12];
        border.lineWidth = 3;
        [teal() setStroke];
        [border stroke];
    }
}

- (BOOL)validateMenuItem:(NSMenuItem*)item {
    if (self.window.attachedSheet || _screen == ELWorking) return NO;
    if (item.action == @selector(selectAll:)) return _screen == ELResults && _text.string.length;
    if (item.action == @selector(choose:)) return self.screen != ELWorking;
    if (item.action == @selector(startOver:)) return self.screen == ELResults;
    return self.screen == ELResults && _result.handle;
}

- (void)notice:(NSString*)message detail:(NSString*)detail {
    NSAlert* alert = [NSAlert new];
    alert.messageText = message;
    alert.informativeText = detail;
    [alert beginSheetModalForWindow:self.window completionHandler:nil];
}

- (void)visit:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"https://bookshiftstudio.com"]];
}

- (void)choose:(id)sender {
    if (self.window.attachedSheet || self.screen == ELWorking) return;
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    UTType* book = [UTType typeWithFilenameExtension:@"epub"];
    if (book) panel.allowedContentTypes = @[ book ];
    panel.allowsMultipleSelection = NO;
    panel.canChooseDirectories = NO;
    panel.prompt = @"Check EPUB";
    [panel beginSheetModalForWindow:self.window
                  completionHandler:^(NSModalResponse response) {
                    if (response == NSModalResponseOK) [self openURLs:panel.URLs];
                  }];
}

- (BOOL)acceptsBooks:(NSArray<NSURL*>*)urls {
    NSURL* url = urls.firstObject;
    return urls.count == 1 && url.isFileURL && [url.pathExtension.lowercaseString isEqualToString:@"epub"];
}

- (BOOL)openURLs:(NSArray<NSURL*>*)urls {
    if (_screen == ELWorking) {
        NSBeep();
        return NO;
    }
    if (![self acceptsBooks:urls]) {
        [self notice:@"Choose one EPUB" detail:@"Drop a single book with the .epub file extension."];
        return NO;
    }
    NSURL* url = urls.firstObject;
    if (url.hasDirectoryPath) {
        [self notice:@"This EPUB is a folder"
              detail:@"Export your book as a single EPUB file, then drop that file here."];
        return NO;
    }
    _result = nil;
    _screen = ELWorking;
    BOOL audit = _audit.state == NSControlStateValueOn;
    NSString* name = display(url.lastPathComponent);
    // Skip two window layouts, a spinner and a VoiceOver interruption for
    // fast checks. Never let a pending timer cover the next book's verdict.
    NSUInteger generation = ++_generation;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
      if (self->_screen != ELWorking || self->_generation != generation) return;
      self->_title.textColor = ink();
      self->_title.stringValue = @"Checking your EPUB…";
      self->_caption.stringValue = @"";
      self->_name.stringValue = name;
      [self changeScreen:ELWorking];
    });

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      @autoreleasepool {
          ELReport* report = [[ELReport alloc] initWithURL:url audit:audit];
          // Formatting a long report can cost more than the validation.
          // Only installing its finished contents needs the window thread.
          NSAttributedString* findings = audit || epublint_count(report.handle) ? report.findings : nil;
          dispatch_async(dispatch_get_main_queue(), ^{
            self->_result = report;
            self->_name.stringValue = name;
            self->_title.stringValue = report.verdict;
            self->_title.textColor = report.tone;
            self->_caption.stringValue = report.summary;
            self->_statusIcon.image = [NSImage imageWithSystemSymbolName:report.symbol
                                                accessibilityDescription:nil];
            self->_statusIcon.contentTintColor = report.tone;
            if (findings.length) {
                [self prepareFindings];
                [self->_text.textStorage setAttributedString:findings];
                [self->_text setSelectedRange:NSMakeRange(0, 0)];
                [self->_text scrollRangeToVisible:NSMakeRange(0, 0)];
            } else if (self->_text.string.length) {
                self->_text.string = @"";
            }
            [self changeScreen:ELResults];
          });
      }
    });
    return YES;
}

- (NSArray<NSURL*>*)files:(id<NSDraggingInfo>)sender {
    return
        [sender.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                                 options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    _hover = _screen != ELWorking && !self.window.attachedSheet &&
             (sender.draggingSourceOperationMask & NSDragOperationCopy) &&
             [self acceptsBooks:[self files:sender]];
    self.needsDisplay = YES;
    return _hover ? NSDragOperationCopy : NSDragOperationNone;
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
    if (self.window.attachedSheet || _screen == ELWorking) {
        [self draggingExited:sender];
        return NSDragOperationNone;
    }
    return _hover ? NSDragOperationCopy : NSDragOperationNone;
}

- (void)draggingExited:(id<NSDraggingInfo>)sender {
    _hover = NO;
    self.needsDisplay = YES;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    [self draggingExited:sender];
    if (self.window.attachedSheet) return NO;
    return [self openURLs:[self files:sender]];
}

- (NSString*)verdict {
    return _result.verdict;
}

- (NSData*)reportJSON {
    return _result.json;
}

- (NSString*)reportText {
    if (!_result) return nil;
    return [NSString stringWithFormat:@"EPUBLint %s  ·  %@\n%@\n%@\n\n%@", epublint_version(),
                                      _name.stringValue, _result.verdict, _result.summary,
                                      _text ? _text.string : @""];
}

- (void)copy:(id)sender {
    [self copyReport:sender];
}

- (void)selectAll:(id)sender {
    if (_screen == ELResults && _text.string.length) {
        [self.window makeFirstResponder:_text];
        [_text selectAll:sender];
    }
}

- (void)copyReport:(id)sender {
    if (self.window.attachedSheet || !_result) return;
    NSPasteboard* board = NSPasteboard.generalPasteboard;
    [board clearContents];
    if ([board setString:self.reportText forType:NSPasteboardTypeString])
        _copy.title = @"Copied";
    else
        [self notice:@"Couldn’t copy the report" detail:@"You can still save the report to a file."];
}

- (void)saveText:(id)sender {
    [self save:NO];
}

- (void)saveJSON:(id)sender {
    [self save:YES];
}

- (void)save:(BOOL)json {
    if (self.window.attachedSheet || !_result) return;
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.allowedContentTypes = @[ json ? UTTypeJSON : UTTypePlainText ];
    panel.nameFieldStringValue =
        [NSString stringWithFormat:@"%@-report.%@", _name.stringValue.stringByDeletingPathExtension,
                                   json ? @"json" : @"txt"];
    panel.message = @"Reports may contain filenames and details from your book.";
    // Bind the save to this revision even if Finder opens another book.
    ELReport* report = _result;
    NSString* text = json ? nil : self.reportText;
    [panel beginSheetModalForWindow:self.window
                  completionHandler:^(NSModalResponse response) {
                    if (response != NSModalResponseOK) return;
                    NSURL* target = panel.URL;
                    struct stat source{}, dest{};
                    if ([target.pathExtension.lowercaseString isEqual:@"epub"] ||
                        ([target.standardizedURL isEqual:report.url.standardizedURL]) ||
                        (!stat(report.url.fileSystemRepresentation, &source) &&
                         !stat(target.fileSystemRepresentation, &dest) && source.st_dev == dest.st_dev &&
                         source.st_ino == dest.st_ino)) {
                        [self notice:@"Choose a different file"
                              detail:@"The report cannot replace your book."];
                        return;
                    }
                    NSData* data = json ? report.json : [text dataUsingEncoding:NSUTF8StringEncoding];
                    NSError* error = nil;
                    if (![data writeToURL:target options:NSDataWritingAtomic error:&error])
                        [self notice:@"Couldn’t save the report"
                              detail:error ? error.localizedDescription : @"Try another folder."];
                  }];
}

@end
