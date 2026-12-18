#import <AppKit/AppKit.h>

typedef NS_ENUM(NSInteger, ELScreen) { ELStart, ELWorking, ELResults };

@interface ELWindow : NSView <NSDraggingDestination, NSMenuItemValidation>
@property(nonatomic, readonly) ELScreen screen;
@property(nonatomic, readonly) NSString* verdict;
@property(nonatomic, readonly) NSString* reportText;
@property(nonatomic, readonly) NSData* reportJSON;
- (instancetype)initWithFrame:(NSRect)frame art:(NSImage*)art;
- (BOOL)openURLs:(NSArray<NSURL*>*)urls;
- (void)choose:(id)sender;
- (void)saveText:(id)sender;
- (void)saveJSON:(id)sender;
- (void)copyReport:(id)sender;
- (void)startOver:(id)sender;
@end
