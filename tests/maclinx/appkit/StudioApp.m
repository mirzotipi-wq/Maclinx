/* SPDX-License-Identifier: GPL-3.0-or-later
 * Maclinx Studio: original AppKit reference workload, not an audio workstation.
 * Public contracts, controls, smoke scope and build instructions: README.md.
 */
#import <Foundation/Foundation.h>
#import <AppKit/NSAlert.h>
#import <AppKit/NSApplication.h>
#import <AppKit/NSAttributedString.h>
#import <AppKit/NSBezierPath.h>
#import <AppKit/NSBitmapImageRep.h>
#import <AppKit/NSButton.h>
#import <AppKit/NSColor.h>
#import <AppKit/NSClipView.h>
#import <AppKit/NSEvent.h>
#import <AppKit/NSFont.h>
#import <AppKit/NSMenu.h>
#import <AppKit/NSMenuItem.h>
#import <AppKit/NSOpenPanel.h>
#import <AppKit/NSPanel.h>
#import <AppKit/NSScrollView.h>
#import <AppKit/NSSlider.h>
#import <AppKit/NSStringDrawing.h>
#import <AppKit/NSTableColumn.h>
#import <AppKit/NSTableView.h>
#import <AppKit/NSTextField.h>
#import <AppKit/NSView.h>
#import <AppKit/NSWindow.h>
#import "StudioProject.h"
#import "StudioGraphicsView.h"
#include "StudioGraphics.h"
#include "StudioWaveform.h"

#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if __has_feature(objc_arc)
#error "This workload currently uses manual reference counting."
#endif

static unsigned smokeChecks, smokeFailures;
static BOOL smokeCompleted;

static void smoke_check(BOOL condition, const char *name)
{
    ++smokeChecks;
    smokeFailures += !condition;
    printf("%s studio-app.%s\n", condition ? "PASS" : "FAIL", name);
}

static void smoke_timeout(int signalNumber)
{
    (void)signalNumber;
    static const char message[] =
        "MACLINX_EVENT {\"version\":1,\"event\":\"timeout\",\"scope\":\"studio-app-smoke\",\"timeout_ns\":30000000000}\n"
        "FAIL studio-app watchdog_timeout\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

static NSColor *rgb(double red, double green, double blue)
{
    return [NSColor colorWithCalibratedRed:red green:green blue:blue alpha:1];
}

static NSColor *track_color(NSUInteger index)
{
    static const double colors[][3] = {{0.12,0.75,0.72}, {0.98,0.65,0.27},
        {0.43,0.66,0.98}, {0.78,0.56,0.88}};
    return rgb(colors[index % 4][0], colors[index % 4][1], colors[index % 4][2]);
}

static void draw_text(NSString *text, NSRect rect, CGFloat size, NSColor *color)
{
    [text drawInRect:rect withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:size],
                                         NSForegroundColorAttributeName:color}];
}

static NSTextField *label(NSString *text, NSRect frame, CGFloat size)
{
    NSTextField *view = [[[NSTextField alloc] initWithFrame:frame] autorelease];
    [view setStringValue:text];
    [view setEditable:NO]; [view setSelectable:NO]; [view setBezeled:NO];
    [view setDrawsBackground:NO]; [view setFont:[NSFont systemFontOfSize:size]];
    [view setTextColor:rgb(0.14,0.20,0.27)];
    return view;
}

@interface MXStudioSurface : NSView
@end
@implementation MXStudioSurface
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect { [rgb(0.94,0.96,0.97) setFill]; [NSBezierPath fillRect:rect]; }
@end

@interface MXPanKnob : NSView {
    double value, dragValue;
    NSPoint dragOrigin;
    NSInteger index;
    id receiver;
    SEL command;
}
- (double)doubleValue;
- (void)setDoubleValue:(double)newValue;
- (NSInteger)tag;
- (void)setTag:(NSInteger)newIndex;
- (void)setTarget:(id)target action:(SEL)action;
@end

@implementation MXPanKnob
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)becomeFirstResponder { [self setNeedsDisplay:YES]; return YES; }
- (BOOL)resignFirstResponder { [self setNeedsDisplay:YES]; return YES; }
- (double)doubleValue { return value; }
- (void)setDoubleValue:(double)newValue { value = fmax(-1, fmin(1, newValue)); [self setNeedsDisplay:YES]; }
- (NSInteger)tag { return index; }
- (void)setTag:(NSInteger)newIndex { index = newIndex; }
- (void)setTarget:(id)target action:(SEL)action { receiver = target; command = action; }
- (void)drawRect:(NSRect)rect
{
    (void)rect;
    NSRect dial = NSInsetRect([self bounds], 5, 5);
    [rgb(0.18,0.25,0.32) setFill]; [[NSBezierPath bezierPathWithOvalInRect:dial] fill];
    BOOL focused = [[self window] firstResponder] == self;
    [(focused ? rgb(0.98,0.65,0.27) : rgb(0.57,0.64,0.69)) setStroke];
    NSBezierPath *ring = [NSBezierPath bezierPathWithOvalInRect:dial];
    [ring setLineWidth:focused ? 3 : 1]; [ring stroke];
    double angle = (-90 + value * 130) * (3.14159265358979323846 / 180.0);
    NSPoint center = NSMakePoint(NSMidX(dial), NSMidY(dial));
    double radius = NSWidth(dial) * 0.35;
    [rgb(0.25,0.87,0.82) setStroke];
    NSBezierPath *indicator = [NSBezierPath bezierPath]; [indicator setLineWidth:3];
    [indicator moveToPoint:center];
    [indicator lineToPoint:NSMakePoint(center.x + cos(angle)*radius, center.y + sin(angle)*radius)];
    [indicator stroke];
}
- (void)mouseDown:(NSEvent *)event
{
    [[self window] makeFirstResponder:self];
    dragOrigin = [event locationInWindow]; dragValue = value;
}
- (void)mouseDragged:(NSEvent *)event
{
    NSPoint current = [event locationInWindow];
    [self setDoubleValue:dragValue + (current.y - dragOrigin.y) / 90.0];
    [NSApp sendAction:command to:receiver from:self];
}
- (void)keyDown:(NSEvent *)event
{
    NSString *characters = [event charactersIgnoringModifiers];
    if (![characters length]) { [super keyDown:event]; return; }
    unichar key = [characters characterAtIndex:0];
    if (key == NSLeftArrowFunctionKey || key == NSDownArrowFunctionKey)
        [self setDoubleValue:value - 0.05];
    else if (key == NSRightArrowFunctionKey || key == NSUpArrowFunctionKey)
        [self setDoubleValue:value + 0.05];
    else { [super keyDown:event]; return; }
    [NSApp sendAction:command to:receiver from:self];
}
@end

@interface MXTimelineView : NSView {
    MXStudioProject *project;
    NSInteger selected;
    double zoom;
    NSSize viewport;
    unsigned draws;
    NSUInteger clipsDrawn;
    BOOL validWaveforms;
}
- (void)setProject:(MXStudioProject *)value;
- (void)setSelectedTrack:(NSInteger)value;
- (NSInteger)selectedTrack;
- (void)setViewportSize:(NSSize)value;
- (double)zoom;
- (unsigned)drawCount;
- (BOOL)validWaveforms;
- (NSUInteger)visibleClipCount;
- (NSUInteger)totalClipCount;
- (void)zoomIn:(id)sender;
- (void)zoomOut:(id)sender;
- (void)resetTimeline:(id)sender;
@end

@implementation MXTimelineView
- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self) { zoom = 1; selected = 0; viewport = frame.size; }
    return self;
}
- (void)dealloc { [project release]; [super dealloc]; }
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)mouseDown:(NSEvent *)event { (void)event; [[self window] makeFirstResponder:self]; }
- (void)setProject:(MXStudioProject *)value
{
    [value retain]; [project release]; project = value; [self setViewportSize:viewport];
}
- (void)setSelectedTrack:(NSInteger)value { selected = value; [self setNeedsDisplay:YES]; }
- (NSInteger)selectedTrack { return selected; }
- (double)zoom { return zoom; }
- (unsigned)drawCount { return draws; }
- (BOOL)validWaveforms { return validWaveforms; }
- (NSUInteger)visibleClipCount { return clipsDrawn; }
- (NSUInteger)totalClipCount { return [[project tracks] count]*MXStudioClipsPerTrack; }
- (void)setViewportSize:(NSSize)value
{
    viewport = value;
    [self setFrameSize:NSMakeSize(fmax(value.width,
        MXStudioTimelineLeft+MXStudioClipsPerTrack*MXStudioClipPitch*zoom+16),
        fmax(value.height, MXStudioTimelineTop+[[project tracks] count]*MXStudioLanePitch))];
    [self setNeedsDisplay:YES];
}
- (void)zoomIn:(id)sender { (void)sender; zoom = fmin(4, zoom * 2); [self setViewportSize:viewport]; }
- (void)zoomOut:(id)sender { (void)sender; zoom = fmax(0.25, zoom / 2); [self setViewportSize:viewport]; }
- (void)resetTimeline:(id)sender { (void)sender; zoom = 1; [self setViewportSize:viewport]; }
- (void)drawRect:(NSRect)dirty
{
    ++draws; validWaveforms = YES; clipsDrawn=0;
    [rgb(0.07,0.11,0.16) setFill]; [NSBezierPath fillRect:dirty];
    CGFloat left=MXStudioTimelineLeft, pitch=MXStudioClipPitch*zoom, clipWidth=MXStudioClipWidth*zoom;
    const size_t frames = 2048;
    const size_t bins=32;
    NSArray *tracks = [project tracks];
    MXStudioIndexRange clips, lanes;
    if (!MXStudioVisibleIndices(MXStudioClipsPerTrack,left,pitch,clipWidth,
            NSMinX(dirty),NSWidth(dirty),&clips) ||
        !MXStudioVisibleIndices([tracks count],MXStudioTimelineTop,MXStudioLanePitch,66,
            NSMinY(dirty),NSHeight(dirty),&lanes)) { validWaveforms=NO; return; }
    draw_text(@"REPEAT PREVIEWS",NSMakeRect(12,8,116,20),9,rgb(0.65,0.72,0.79));
    for (NSUInteger clip=clips.first;clip<clips.limit;++clip) {
        if (clip%4) continue;
        draw_text([NSString stringWithFormat:@"%.2f s",[project duration]*clip/MXStudioClipsPerTrack],
            NSMakeRect(left+clip*pitch,8,70,18),9,rgb(0.65,0.72,0.79));
    }
    for (NSUInteger trackIndex=lanes.first;trackIndex<lanes.limit;++trackIndex) {
        CGFloat top=MXStudioTimelineTop+trackIndex*MXStudioLanePitch;
        NSRect lane = NSMakeRect(0,top,NSWidth([self bounds]),66);
        if (!NSIntersectsRect(dirty,lane)) continue;
        [(selected == (NSInteger)trackIndex ? rgb(0.13,0.22,0.29) : rgb(0.10,0.15,0.21)) setFill];
        [NSBezierPath fillRect:lane];
        NSDictionary *track = [tracks objectAtIndex:trackIndex];
        NSColor *color = [[track objectForKey:@"mute"] boolValue] ? rgb(0.45,0.49,0.54) : track_color(trackIndex);
        draw_text([track objectForKey:@"name"], NSMakeRect(12,top+11,110,20), 12, color);
        draw_text([NSString stringWithFormat:@"%.0f Hz", [[track objectForKey:@"frequency"] doubleValue]],
                  NSMakeRect(12,top+34,110,18), 10, rgb(0.67,0.73,0.79));
        float samples[2048], minimums[32], maximums[32];
        double gain = [[track objectForKey:@"gain"] doubleValue];
        if ([[track objectForKey:@"mute"] boolValue]) gain = 0;
        for (size_t sample = 0; sample < frames; ++sample)
            samples[sample] = (float)(gain * MXStudioSampleAt([[track objectForKey:@"frequency"] doubleValue],
                                                             [project sampleRate], sample));
        if (!MXStudioWaveformBins(samples,frames,1,0,bins,minimums,maximums)) {
            validWaveforms = NO; continue;
        }
        NSBezierPath *wave = [NSBezierPath bezierPath]; [wave setLineWidth:1];
        CGFloat middle = top + 33;
        for (NSUInteger clip=clips.first;clip<clips.limit;++clip) {
            CGFloat x=left+clip*pitch;
            NSRect tile=NSMakeRect(x,top+6,clipWidth,54);
            [[color colorWithAlphaComponent:0.16] setFill]; [NSBezierPath fillRect:tile];
            if (zoom>=1) draw_text([NSString stringWithFormat:@"%lu.%lu",(unsigned long)trackIndex+1,(unsigned long)clip+1],
                NSMakeRect(x+3,top+8,clipWidth-6,13),8,color);
            for (size_t bin=0;bin<bins;++bin) {
                CGFloat point=x+3+(clipWidth-6)*bin/(bins-1);
                [wave moveToPoint:NSMakePoint(point,middle-maximums[bin]*9)];
                [wave lineToPoint:NSMakePoint(point,middle-minimums[bin]*9)];
            }
            [color setFill];
            for (NSUInteger control=0;control<3;++control)
                [NSBezierPath fillRect:NSMakeRect(x+3+control*(clipWidth-6)/3,top+56,(clipWidth-9)/3,2)];
            ++clipsDrawn;
        }
        [color setStroke]; [wave stroke];
    }
}
@end

@interface MXTrackTable : NSTableView
@end
@implementation MXTrackTable
- (NSMenu *)menuForEvent:(NSEvent *)event
{
    NSInteger row = [self rowAtPoint:[self convertPoint:[event locationInWindow] fromView:nil]];
    if (row >= 0) [self selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row] byExtendingSelection:NO];
    return [super menuForEvent:event];
}
@end

@interface MXStudioController : NSObject <NSApplicationDelegate, NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate> {
    BOOL smoke, dirty;
    MXStudioProject *project;
    NSURL *projectURL;
    NSWindow *window;
    NSPanel *inspector;
    NSView *root, *mixerDocument;
    NSScrollView *trackScroll, *timelineScroll, *mixerScroll;
    MXTrackTable *trackTable;
    MXTimelineView *timeline;
    MXStudioGraphicsView *graphics;
    NSTextField *heading, *status, *inspectorText;
    NSMutableArray *gains, *pans, *values;
    NSMenu *mainMenu, *contextMenu;
    NSUInteger resizeEvents;
}
- (instancetype)initWithSmoke:(BOOL)value;
- (void)layoutContent;
- (void)buildMixer;
- (void)refresh;
- (void)timelineBoundsChanged:(NSNotification *)notification;
- (void)gainChanged:(id)sender;
- (void)panChanged:(id)sender;
- (void)centerPan:(id)sender;
- (void)zoomIn:(id)sender;
- (void)zoomOut:(id)sender;
- (void)resetTimeline:(id)sender;
- (void)showProjectInfo:(id)sender;
- (void)openProject:(id)sender;
- (void)saveProject:(id)sender;
- (void)saveProjectAs:(id)sender;
- (BOOL)saveToURL:(NSURL *)url;
- (BOOL)openURL:(NSURL *)url;
- (void)reportError:(NSError *)error;
- (BOOL)confirmDiscard;
- (void)runSmoke;
@end

static NSButton *button(NSString *title, NSRect frame, id target, SEL action)
{
    NSButton *view = [[[NSButton alloc] initWithFrame:frame] autorelease];
    [view setTitle:title]; [view setTarget:target]; [view setAction:action];
    [view setBezelStyle:NSRoundedBezelStyle]; return view;
}

static void menu_item(NSMenu *menu, NSString *title, SEL action, NSString *key, id target)
{
    NSMenuItem *item = [[[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:key] autorelease];
    [item setTarget:target]; [item setKeyEquivalentModifierMask:NSEventModifierFlagCommand];
    [menu addItem:item];
}

@implementation MXStudioController
- (instancetype)initWithSmoke:(BOOL)value
{
    self = [super init];
    if (self) {
        smoke = value; project = [[MXStudioProject alloc] init];
        gains = [[NSMutableArray alloc] init]; pans = [[NSMutableArray alloc] init]; values = [[NSMutableArray alloc] init];
    }
    return self;
}
- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [window setDelegate:nil]; [trackTable setDelegate:nil]; [trackTable setDataSource:nil];
    [project release]; [projectURL release]; [inspector release]; [window release];
    [trackScroll release]; [timelineScroll release]; [mixerScroll release];
    [trackTable release]; [timeline release]; [graphics release]; [gains release]; [pans release]; [values release];
    [mainMenu release]; [contextMenu release]; [super dealloc];
}
- (void)applicationDidFinishLaunching:(NSNotification *)note
{
    (void)note;
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1120,880)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    [window setTitle:@"Maclinx Studio — Reference Workload"];
    [window setReleasedWhenClosed:NO]; [window setContentMinSize:NSMakeSize(900,740)]; [window setDelegate:self];
    root = [[[MXStudioSurface alloc] initWithFrame:NSMakeRect(0,0,1120,880)] autorelease];
    [window setContentView:root];
    heading = label(@"MACLINX STUDIO", NSMakeRect(20,17,450,30), 23); [root addSubview:heading];
    [root addSubview:label(@"Original signal workspace",NSMakeRect(22,49,340,20),12)];
    NSButton *open = button(@"Open…",NSMakeRect(780,22,94,30),self,@selector(openProject:));
    NSButton *save = button(@"Save…",NSMakeRect(880,22,94,30),self,@selector(saveProject:));
    NSButton *info = button(@"Project Info",NSMakeRect(980,22,118,30),self,@selector(showProjectInfo:));
    [open setAutoresizingMask:NSViewMinXMargin]; [save setAutoresizingMask:NSViewMinXMargin];
    [info setAutoresizingMask:NSViewMinXMargin]; [root addSubview:open]; [root addSubview:save]; [root addSubview:info];
    [root addSubview:label(@"TRACKS",NSMakeRect(20,85,200,20),11)];
    [root addSubview:label(@"CLIP GRID · REPEATED SIGNAL PREVIEWS",NSMakeRect(250,85,480,20),11)];
    trackTable = [[MXTrackTable alloc] initWithFrame:NSMakeRect(0,0,208,400)];
    NSTableColumn *name = [[[NSTableColumn alloc] initWithIdentifier:@"name"] autorelease];
    [name setTitle:@"Track"]; [name setWidth:122]; [name setEditable:NO]; [trackTable addTableColumn:name];
    NSTableColumn *frequency = [[[NSTableColumn alloc] initWithIdentifier:@"frequency"] autorelease];
    [frequency setTitle:@"Tone"]; [frequency setWidth:75]; [frequency setEditable:NO]; [trackTable addTableColumn:frequency];
    [trackTable setDataSource:self]; [trackTable setDelegate:self]; [trackTable setRowHeight:34];
    [trackTable setAllowsEmptySelection:NO]; [trackTable setAllowsMultipleSelection:NO];
    trackScroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    [trackScroll setHasVerticalScroller:YES]; [trackScroll setDocumentView:trackTable];
    timeline = [[MXTimelineView alloc] initWithFrame:NSMakeRect(0,0,840,360)]; [timeline setProject:project];
    timelineScroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    [timelineScroll setHasVerticalScroller:YES]; [timelineScroll setHasHorizontalScroller:YES];
    [timelineScroll setDocumentView:timeline];
    graphics = [[MXStudioGraphicsView alloc] initWithFrame:NSZeroRect];
    [graphics setProject:project selectedTrack:0];
    [[timelineScroll contentView] setPostsBoundsChangedNotifications:YES];
    [timeline setPostsFrameChangedNotifications:YES];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(timelineBoundsChanged:)
        name:NSViewBoundsDidChangeNotification object:[timelineScroll contentView]];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(timelineBoundsChanged:)
        name:NSViewFrameDidChangeNotification object:timeline];
    mixerScroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    [mixerScroll setHasHorizontalScroller:YES]; [mixerScroll setHasVerticalScroller:NO];
    status = label(@"Ready",NSMakeRect(20,690,1060,22),11);
    [root addSubview:trackScroll]; [root addSubview:timelineScroll]; [root addSubview:graphics];
    [root addSubview:mixerScroll]; [root addSubview:status];
    [self buildMixer]; [self layoutContent];
    mainMenu = [[NSMenu alloc] initWithTitle:@"Main"];
    NSMenu *application = [[[NSMenu alloc] initWithTitle:@"Maclinx Studio"] autorelease];
    menu_item(application,@"Project Info",@selector(showProjectInfo:),@"i",self);
    [application addItem:[NSMenuItem separatorItem]];
    menu_item(application,@"Quit Maclinx Studio",@selector(terminate:),@"q",NSApp);
    NSMenu *file = [[[NSMenu alloc] initWithTitle:@"File"] autorelease];
    menu_item(file,@"Open…",@selector(openProject:),@"o",self);
    menu_item(file,@"Save",@selector(saveProject:),@"s",self);
    menu_item(file,@"Save As…",@selector(saveProjectAs:),@"s",self);
    [[file itemAtIndex:2] setKeyEquivalentModifierMask:NSEventModifierFlagCommand|NSEventModifierFlagShift];
    NSMenu *view = [[[NSMenu alloc] initWithTitle:@"View"] autorelease];
    menu_item(view,@"Zoom In",@selector(zoomIn:),@"=",nil);
    menu_item(view,@"Zoom Out",@selector(zoomOut:),@"-",nil);
    menu_item(view,@"Reset Timeline",@selector(resetTimeline:),@"0",nil);
    for (NSMenu *submenu in @[application,file,view]) {
        NSMenuItem *item = [[[NSMenuItem alloc] initWithTitle:[submenu title] action:NULL keyEquivalent:@""] autorelease];
        [item setSubmenu:submenu]; [mainMenu addItem:item];
    }
    [NSApp setMainMenu:mainMenu];
    contextMenu = [[NSMenu alloc] initWithTitle:@"Track"];
    menu_item(contextMenu,@"Center Selected Pan",@selector(centerPan:),@"",self);
    menu_item(contextMenu,@"Project Info",@selector(showProjectInfo:),@"",self);
    [trackTable setMenu:contextMenu];
    [trackTable reloadData];
    [trackTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    [trackTable setNextKeyView:timeline]; [timeline setNextKeyView:[gains firstObject]];
    [window center]; [window makeKeyAndOrderFront:self]; [window makeFirstResponder:trackTable];
    [NSApp activateIgnoringOtherApps:YES]; [self refresh];
    if (smoke) [self performSelector:@selector(runSmoke) withObject:nil afterDelay:0.15];
}
- (void)layoutContent
{
    NSSize size = [root bounds].size;
    CGFloat top = 110, bottom = 425, width = fmax(320,size.width-270), height = fmax(180,size.height-top-bottom);
    [trackScroll setFrame:NSMakeRect(20,top,210,height)];
    [timelineScroll setFrame:NSMakeRect(250,top,width,height)];
    [timeline setViewportSize:[timelineScroll contentSize]];
    [graphics setFrame:NSMakeRect(20,size.height-405,size.width-40,176)];
    [self timelineBoundsChanged:nil];
    [mixerScroll setFrame:NSMakeRect(20,size.height-207,size.width-40,170)];
    [status setFrame:NSMakeRect(20,size.height-28,size.width-40,20)];
    [mixerDocument setFrameSize:NSMakeSize(fmax(size.width-40,[[project tracks] count]*138),150)];
}
- (void)windowDidResize:(NSNotification *)note { (void)note; ++resizeEvents; [self layoutContent]; }
- (void)windowDidChangeBackingProperties:(NSNotification *)note
{ (void)note; [graphics updateBacking]; [timeline setNeedsDisplay:YES]; }
- (void)timelineBoundsChanged:(NSNotification *)notification
{
    (void)notification;
    [graphics setTimelineViewport:[[timelineScroll contentView] documentVisibleRect]
                    documentSize:[timeline bounds].size];
}
- (void)buildMixer
{
    [gains removeAllObjects]; [pans removeAllObjects]; [values removeAllObjects];
    mixerDocument = [[[MXStudioSurface alloc] initWithFrame:NSMakeRect(0,0,[[project tracks] count]*138,150)] autorelease];
    [mixerScroll setDocumentView:mixerDocument];
    NSUInteger index = 0;
    for (NSDictionary *track in [project tracks]) {
        CGFloat x = index*138;
        NSTextField *title = label([track objectForKey:@"name"],NSMakeRect(x+10,7,125,21),12);
        [mixerDocument addSubview:title];
        [mixerDocument addSubview:label(@"GAIN",NSMakeRect(x+10,29,115,16),9)];
        NSSlider *gain = [[[NSSlider alloc] initWithFrame:NSMakeRect(x+8,46,120,21)] autorelease];
        [gain setMinValue:0]; [gain setMaxValue:2]; [gain setDoubleValue:[[track objectForKey:@"gain"] doubleValue]];
        [gain setTag:(NSInteger)index]; [gain setContinuous:YES]; [gain setTarget:self]; [gain setAction:@selector(gainChanged:)];
        [gain setToolTip:@"Track gain, 0 to 2"];
        MXPanKnob *pan = [[[MXPanKnob alloc] initWithFrame:NSMakeRect(x+8,75,55,55)] autorelease];
        [pan setTag:(NSInteger)index]; [pan setDoubleValue:[[track objectForKey:@"pan"] doubleValue]];
        [pan setTarget:self action:@selector(panChanged:)]; [pan setToolTip:@"Pan: drag vertically or use arrow keys"];
        NSTextField *value = label(@"",NSMakeRect(x+68,83,68,45),10);
        [value setUsesSingleLineMode:NO]; [[value cell] setWraps:YES];
        [gain setNextKeyView:pan];
        [mixerDocument addSubview:gain]; [mixerDocument addSubview:pan]; [mixerDocument addSubview:value];
        [gains addObject:gain]; [pans addObject:pan]; [values addObject:value]; ++index;
    }
    for (NSUInteger index2 = 0; index2 < [pans count]; ++index2)
        [[pans objectAtIndex:index2] setNextKeyView:index2+1 < [gains count] ? [gains objectAtIndex:index2+1] : trackTable];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return (NSInteger)[[project tracks] count]; }
- (id)tableView:(NSTableView *)table objectValueForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
    (void)table;
    if (row < 0 || (NSUInteger)row >= [[project tracks] count]) return nil;
    NSDictionary *track = [[project tracks] objectAtIndex:(NSUInteger)row];
    return [[column identifier] isEqual:@"frequency"] ?
        [NSString stringWithFormat:@"%.0f Hz",[[track objectForKey:@"frequency"] doubleValue]] : [track objectForKey:@"name"];
}
- (void)tableViewSelectionDidChange:(NSNotification *)note { (void)note; [self refresh]; }
- (void)refresh
{
    NSArray *tracks = [project tracks];
    for (NSUInteger index = 0; index < [tracks count] && index < [gains count]; ++index) {
        NSDictionary *track = [tracks objectAtIndex:index];
        double gain = [[track objectForKey:@"gain"] doubleValue], pan = [[track objectForKey:@"pan"] doubleValue];
        [[gains objectAtIndex:index] setDoubleValue:gain]; [[pans objectAtIndex:index] setDoubleValue:pan];
        [[values objectAtIndex:index] setStringValue:[NSString stringWithFormat:@"%.2f gain\n%+.2f pan",gain,pan]];
    }
    [timeline setSelectedTrack:[trackTable selectedRow]]; [timeline setNeedsDisplay:YES];
    [graphics setProject:project selectedTrack:[trackTable selectedRow]];
    [window setDocumentEdited:dirty];
    [status setStringValue:[NSString stringWithFormat:@"%lu tracks  ·  %lu synthetic tiles  ·  %.1f s project  ·  %.0f Hz  ·  %@  ·  Preview only",
        (unsigned long)[tracks count],(unsigned long)[timeline totalClipCount],
        [project duration],[project sampleRate],dirty ? @"Unsaved changes" : @"Ready"]];
    if (inspectorText) [inspectorText setStringValue:[NSString stringWithFormat:
        @"Maclinx Studio Reference Workload\n\n%lu synthetic tracks\nDuration: %.1f seconds\nSample rate: %.0f Hz\n\nAdjust gain and pan, inspect the preview, and save a .mxstudio project.",
        (unsigned long)[tracks count],[project duration],[project sampleRate]]];
}
- (void)reportError:(NSError *)error
{
    NSString *message = [error localizedDescription] ?: @"The project operation did not complete.";
    [status setStringValue:message];
    if (!smoke) {
        NSAlert *alert = [[[NSAlert alloc] init] autorelease];
        [alert setMessageText:@"Project could not be updated"]; [alert setInformativeText:message];
        [alert addButtonWithTitle:@"OK"]; [alert runModal];
    }
}
- (void)gainChanged:(id)sender
{
    NSUInteger index = (NSUInteger)[sender tag];
    if (index >= [[project tracks] count]) return;
    NSError *error = nil;
    double pan = [[[[project tracks] objectAtIndex:index] objectForKey:@"pan"] doubleValue];
    if ([project setGain:[sender doubleValue] pan:pan forTrack:index error:&error]) dirty = YES;
    else [self reportError:error];
    [self refresh];
}
- (void)panChanged:(id)sender
{
    NSUInteger index = (NSUInteger)[sender tag];
    if (index >= [[project tracks] count]) return;
    NSError *error = nil;
    double gain = [[[[project tracks] objectAtIndex:index] objectForKey:@"gain"] doubleValue];
    if ([project setGain:gain pan:[sender doubleValue] forTrack:index error:&error]) dirty = YES;
    else [self reportError:error];
    [self refresh];
}
- (void)centerPan:(id)sender
{
    (void)sender; NSInteger row = [trackTable selectedRow];
    if (row >= 0 && (NSUInteger)row < [pans count]) {
        MXPanKnob *pan = [pans objectAtIndex:(NSUInteger)row]; [pan setDoubleValue:0]; [self panChanged:pan];
    }
}
- (void)zoomIn:(id)sender { [timeline zoomIn:sender]; }
- (void)zoomOut:(id)sender { [timeline zoomOut:sender]; }
- (void)resetTimeline:(id)sender { [timeline resetTimeline:sender]; }
- (void)showProjectInfo:(id)sender
{
    (void)sender;
    if (!inspector) {
        inspector = [[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,390,235)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskUtilityWindow
            backing:NSBackingStoreBuffered defer:NO];
        [inspector setReleasedWhenClosed:NO]; [inspector setTitle:@"Project Info"];
        inspectorText = label(@"",NSMakeRect(18,18,354,195),13);
        [inspectorText setUsesSingleLineMode:NO]; [[inspectorText cell] setWraps:YES];
        [[inspector contentView] addSubview:inspectorText]; [inspector center];
    }
    [self refresh]; [inspector orderFront:self];
}
- (BOOL)saveToURL:(NSURL *)url
{
    NSError *error = nil;
    if (![project writeToURL:url error:&error]) { [self reportError:error]; return NO; }
    [url retain]; [projectURL release]; projectURL = url; dirty = NO;
    [window setRepresentedURL:url]; [self refresh]; return YES;
}
- (BOOL)openURL:(NSURL *)url
{
    NSError *error = nil;
    MXStudioProject *loaded = [MXStudioProject readFromURL:url error:&error];
    if (!loaded) { [self reportError:error]; return NO; }
    /* Keep focus on a surviving view before replacing the mixer controls. */
    if ([trackTable acceptsFirstResponder]) [window makeFirstResponder:trackTable];
    [loaded retain]; [project release]; project = loaded;
    [url retain]; [projectURL release]; projectURL = url; dirty = NO;
    [timeline setProject:project]; [trackTable reloadData]; [self buildMixer]; [self layoutContent];
    [trackTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    [timeline setNextKeyView:[gains firstObject]]; [window setRepresentedURL:url]; [self refresh]; return YES;
}
- (void)saveProjectAs:(id)sender
{
    (void)sender; NSSavePanel *panel = [NSSavePanel savePanel];
    [panel setAllowedFileTypes:@[@"mxstudio"]]; [panel setNameFieldStringValue:@"Untitled.mxstudio"];
    [panel setTitle:@"Save Maclinx Studio Project"];
    if ([panel runModal] == NSModalResponseOK && [panel URL]) [self saveToURL:[panel URL]];
}
- (void)saveProject:(id)sender { if (projectURL) [self saveToURL:projectURL]; else [self saveProjectAs:sender]; }
- (BOOL)confirmDiscard
{
    if (!dirty || smoke) return YES;
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    [alert setMessageText:@"Save this project’s changes?"];
    [alert setInformativeText:@"Save the current gain and pan settings before leaving this project."];
    [alert addButtonWithTitle:@"Save"]; [alert addButtonWithTitle:@"Cancel"]; [alert addButtonWithTitle:@"Discard Changes"];
    NSModalResponse response = [alert runModal];
    if (response == NSAlertFirstButtonReturn) { [self saveProject:self]; return !dirty; }
    if (response == NSAlertThirdButtonReturn) return YES;
    return NO;
}
- (void)openProject:(id)sender
{
    (void)sender; if (![self confirmDiscard]) return;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    [panel setAllowedFileTypes:@[@"mxstudio"]]; [panel setCanChooseFiles:YES]; [panel setCanChooseDirectories:NO];
    [panel setAllowsMultipleSelection:NO]; [panel setTitle:@"Open Maclinx Studio Project"];
    if ([panel runModal] == NSModalResponseOK && [panel URL]) [self openURL:[panel URL]];
}
- (BOOL)windowShouldClose:(id)sender
{
    (void)sender; BOOL close = [self confirmDiscard];
    if (close) dirty = NO; /* The accepted close should not prompt again at termination. */
    return close;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)application { (void)application; return YES; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)application
{ (void)application; return [self confirmDiscard] ? NSTerminateNow : NSTerminateCancel; }

- (void)runSmoke
{
    @try {
        smoke_check(window != nil && [window isVisible] && [root window] == window, "window_visible_and_attached");
        smoke_check(([window styleMask] & NSWindowStyleMaskResizable) != 0, "window_resizable");
        smoke_check([trackTable numberOfRows] == (NSInteger)[[project tracks] count] && [trackTable numberOfRows] > 0,
                    "table_matches_project");
        smoke_check([gains count] == [[project tracks] count] && [pans count] == [gains count], "mixer_controls_match_tracks");
        if (![gains count] || ![pans count]) [NSException raise:@"MXSmokeSetup" format:@"Missing mixer controls"];
        NSSlider *gain = [gains objectAtIndex:0]; [gain setDoubleValue:0.25];
        smoke_check([gain sendAction:[gain action] to:[gain target]], "gain_target_action");
        smoke_check(fabs([[[[project tracks] objectAtIndex:0] objectForKey:@"gain"] doubleValue]-0.25)<1e-9,
                    "gain_updates_model");
        MXPanKnob *pan = [pans objectAtIndex:0]; [pan setDoubleValue:0]; [self panChanged:pan];
        smoke_check([window makeFirstResponder:pan] && [window firstResponder] == pan, "pan_first_responder");
        unichar right = NSRightArrowFunctionKey;
        NSString *characters = [NSString stringWithCharacters:&right length:1];
        NSEvent *arrow = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
            windowNumber:[window windowNumber] context:nil characters:characters charactersIgnoringModifiers:characters
            isARepeat:NO keyCode:124];
        smoke_check(arrow != nil, "synthetic_key_event_created");
        if (arrow) [window sendEvent:arrow];
        smoke_check(fabs([pan doubleValue]-0.05)<1e-9 &&
            fabs([[[[project tracks] objectAtIndex:0] objectForKey:@"pan"] doubleValue]-0.05)<1e-9, "key_dispatch_updates_pan");
        [trackTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [contextMenu performActionForItemAtIndex:0];
        smoke_check(fabs([[[[project tracks] objectAtIndex:0] objectForKey:@"pan"] doubleValue])<1e-9, "context_menu_action");
        smoke_check([window makeFirstResponder:timeline] && [window firstResponder] == timeline,
                    "timeline_accepts_focus");
        smoke_check([NSApp sendAction:@selector(zoomIn:) to:nil from:self] && [timeline zoom] == 2,
                    "responder_chain_zoom");
        NSEvent *shortcut = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
            modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:[window windowNumber] context:nil
            characters:@"0" charactersIgnoringModifiers:@"0" isARepeat:NO keyCode:29];
        smoke_check(shortcut != nil && [mainMenu performKeyEquivalent:shortcut] && [timeline zoom] == 1,
                    "menu_keyboard_equivalent");
        NSUInteger beforeResize = resizeEvents;
        CGFloat previousWidth = NSWidth([timelineScroll frame]);
        [window setContentSize:NSMakeSize(1180,770)]; [window displayIfNeeded];
        smoke_check(resizeEvents > beforeResize && NSWidth([timelineScroll frame]) > previousWidth,
                    "window_resize_updates_layout");
        smoke_check([timeline totalClipCount]>=4096 && NSWidth([timeline bounds])>10000,
                    "graphics_large_timeline");
        NSUInteger beforeScroll=[graphics viewportUpdateCount];
        NSClipView *clip=[timelineScroll contentView];
        [clip scrollToPoint:NSMakePoint(NSWidth([timeline bounds])/2,0)];
        [timelineScroll reflectScrolledClipView:clip]; [window displayIfNeeded];
        NSRect visible=[clip documentVisibleRect], overview=[graphics timelineViewport];
        smoke_check([graphics viewportUpdateCount]>beforeScroll && NSMinX(visible)>1000 &&
            fabs(NSMinX(visible)-NSMinX(overview))<1e-6 && fabs(NSWidth(visible)-NSWidth(overview))<1e-6,
            "graphics_scroll_synchronizes_overview");
        unsigned beforeDrawing = [timeline drawCount];
        // Cache only the viewport: the large document is deliberately not one huge bitmap.
        NSBitmapImageRep *bitmap = [timeline bitmapImageRepForCachingDisplayInRect:visible];
        if (bitmap) [timeline cacheDisplayInRect:visible toBitmapImageRep:bitmap];
        NSColor *painted = bitmap && [bitmap pixelsWide] > 1 && [bitmap pixelsHigh] > 1 ?
            [bitmap colorAtX:1 y:1] : nil;
        smoke_check(bitmap != nil && [bitmap pixelsWide] > 0 && [bitmap pixelsHigh] > 0 &&
            [timeline drawCount] > beforeDrawing && [timeline validWaveforms] &&
            painted != nil && [painted alphaComponent] > 0.99, "waveform_cached_drawing");
        smoke_check([timeline visibleClipCount]>0 && [timeline visibleClipCount]<[timeline totalClipCount],
                    "graphics_visible_range_culling");
        [trackTable selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        smoke_check([graphics selectedTrack]==1 && [timeline selectedTrack]==1 && [graphics analysisValid],
                    "graphics_selection_synchronizes_views");
        [trackTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        NSUInteger graphicsBefore=[graphics drawCount];
        NSBitmapImageRep *scope=[graphics bitmapImageRepForCachingDisplayInRect:[graphics bounds]];
        if (scope) [graphics cacheDisplayInRect:[graphics bounds] toBitmapImageRep:scope];
        smoke_check(scope!=nil && [graphics drawCount]>graphicsBefore && [graphics overviewElementCount]>=4096 &&
            [graphics analysisValid],"graphics_thousands_of_overview_tiles_drawn");
        [graphics updateBacking];
        smoke_check([graphics layerTreeReady],"graphics_layer_model_prepared");
        NSRect logical=NSMakeRect(2,3,100,50), backing=[graphics convertRectToBacking:logical];
        NSRect roundtrip=[graphics convertRectFromBacking:backing];
        CGFloat backingScale=[window backingScaleFactor];
        smoke_check(isfinite(backingScale) && backingScale>0 &&
            isfinite(NSWidth(backing)) && NSWidth(backing)>0 &&
            fabs(NSMinX(roundtrip)-NSMinX(logical))<1e-6 && fabs(NSMinY(roundtrip)-NSMinY(logical))<1e-6 &&
            fabs(NSWidth(roundtrip)-NSWidth(logical))<1e-6 && fabs(NSHeight(roundtrip)-NSHeight(logical))<1e-6,
            "graphics_backing_coordinate_roundtrip");
        NSMutableDictionary *observation=[NSMutableDictionary dictionaryWithDictionary:[graphics observations]];
        [observation setObject:@([timeline totalClipCount]) forKey:@"timeline_clip_count"];
        [observation setObject:@([timeline visibleClipCount]) forKey:@"timeline_clips_last_draw"];
        NSData *json=[NSJSONSerialization dataWithJSONObject:observation options:0 error:NULL];
        smoke_check(json!=nil,"graphics_observations_serializable");
        if (json) {
            fputs("MACLINX_GRAPHICS ",stdout); fwrite([json bytes],1,[json length],stdout); fputc('\n',stdout);
        }
        [self showProjectInfo:self]; smoke_check([inspector isVisible], "inspector_panel_visible"); [inspector orderOut:self];
        NSOpenPanel *open = [NSOpenPanel openPanel]; [open setCanChooseFiles:YES]; [open setCanChooseDirectories:NO];
        NSSavePanel *save = [NSSavePanel savePanel]; [save setAllowedFileTypes:@[@"mxstudio"]];
        smoke_check(open != nil && save != nil && [open canChooseFiles] && ![open canChooseDirectories] &&
            [[save allowedFileTypes] containsObject:@"mxstudio"], "file_panel_configuration");
        char temporary[] = "/tmp/maclinx-studio-XXXXXX";
        char *created = mkdtemp(temporary);
        smoke_check(created != NULL, "unique_document_fixture");
        if (created) {
            printf("FIXTURE_ROOT %s\n",created);
            NSURL *url = [NSURL fileURLWithPath:[[NSString stringWithUTF8String:created] stringByAppendingPathComponent:@"smoke.mxstudio"]];
            NSDictionary *saved = [[project propertyListRepresentation] retain];
            BOOL wrote = [self saveToURL:url]; smoke_check(wrote && !dirty, "save_project_action_path");
            [gain setDoubleValue:0.65]; [self gainChanged:gain];
            BOOL opened = wrote && [self openURL:url];
            smoke_check(opened && [[project propertyListRepresentation] isEqual:saved] && !dirty,
                        "open_project_restores_saved_model");
            [saved release];
        }
    } @catch (id exception) { (void)exception; smoke_check(NO,"unexpected_exception"); }
    [inspector orderOut:self]; [window orderOut:self];
    smokeCompleted = YES;
    printf("%s studio-app assertions=%u failures=%u\n",smokeFailures ? "FAIL" : "PASS",smokeChecks,smokeFailures);
    [NSApp stop:self];
    NSEvent *wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0
        timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0];
    if (wake) [NSApp postEvent:wake atStart:YES];
}
@end

int main(int argc, char **argv)
{
    BOOL smoke = NO;
    if (argc == 2 && strcmp(argv[1],"--smoke") == 0) smoke = YES;
    else if (argc != 1) { fprintf(stderr,"Usage: %s [--smoke]\n",argv[0]); return 64; }
    if (setvbuf(stdout,NULL,_IONBF,0) != 0) return 1;
    if (smoke) {
        if (signal(SIGALRM,smoke_timeout) == SIG_ERR) return 1;
        alarm(30);
    }
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    [NSApplication sharedApplication];
    MXStudioController *controller = [[MXStudioController alloc] initWithSmoke:smoke];
    if (!controller || !NSApp) { [controller release]; [pool drain]; return 1; }
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp setDelegate:controller];
    @try { [NSApp run]; }
    @catch (id exception) { (void)exception; ++smokeFailures; fputs("FAIL studio-app application_exception\n",stderr); }
    [NSApp setDelegate:nil]; [controller release]; [pool drain];
    if (smoke) alarm(0);
    return smokeFailures || (smoke && !smokeCompleted) ? 1 : 0;
}
