/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original AppKit/QuartzCore workload. Layer-model state is not rendering proof. */
#import "StudioGraphicsView.h"
#import "StudioProject.h"
#include "StudioWaveform.h"
#import <Foundation/Foundation.h>
#import <AppKit/NSBezierPath.h>
#import <AppKit/NSAttributedString.h>
#import <AppKit/NSColor.h>
#import <AppKit/NSFont.h>
#import <AppKit/NSStringDrawing.h>
#import <AppKit/NSWindow.h>
#import <QuartzCore/CALayer.h>
#import <QuartzCore/CATransaction.h>
#include <math.h>
#include <string.h>

static NSColor *color(double red, double green, double blue)
{ return [NSColor colorWithCalibratedRed:red green:green blue:blue alpha:1]; }
static void text(NSString *value, NSRect rect, CGFloat size, NSColor *ink)
{
    [value drawInRect:rect withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:size],
                                           NSForegroundColorAttributeName:ink}];
}
static id number(double value) { return isfinite(value) ? @(value) : [NSNull null]; }

@interface MXStudioLayerHost : NSView
@end
@implementation MXStudioLayerHost
- (BOOL)isFlipped { return YES; }
@end

@implementation MXStudioGraphicsView
- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self) {
        _layerHost = [[MXStudioLayerHost alloc] initWithFrame:NSZeroRect];
        _signalLayers = [[NSMutableArray alloc] init];
        _layerStatus = [@"awaiting-window" copy];
        _previewSource = [@"Generated tone preview" copy];
        _displayScale = 1;
        [self addSubview:_layerHost];
    }
    return self;
}
- (void)dealloc
{
    [_layerHost setLayer:nil];
    [_layerRoot release]; [_layerHost release]; [_signalLayers release];
    [_layerStatus release]; [_previewSource release]; [_project release];
    [super dealloc];
}
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)analysisValid { return _analysisValid; }
- (NSInteger)selectedTrack { return _selected; }
- (NSUInteger)drawCount { return _draws; }
- (NSUInteger)overviewElementCount { return _overviewElements; }
- (NSUInteger)viewportUpdateCount { return _viewportUpdates; }
- (NSRect)timelineViewport { return _timelineVisible; }
- (void)setLayerStatus:(NSString *)value
{ [value retain]; [_layerStatus release]; _layerStatus = value; }
- (BOOL)layerTreeReady
{
    CGFloat scale=[[self window] backingScaleFactor];
    return _layerRoot && [_layerHost wantsLayer] && [_layerHost layer] == _layerRoot &&
        [[_layerRoot sublayers] count] == MXStudioSpectrumBins+2 &&
        [_signalLayers count] == MXStudioSpectrumBins+2 &&
        CGRectGetWidth([_layerRoot bounds]) > 0 && CGRectGetHeight([_layerRoot bounds]) > 0 &&
        isfinite(scale) && scale>0 && fabs([_layerRoot contentsScale]-scale)<1e-9;
}
- (void)updateBacking
{
    if (![self window] || !_layerHost) return;
    BOOL transaction = NO;
    @try {
        if (!_layerRoot) {
            _layerRoot = [[CALayer alloc] init];
            [_layerRoot setGeometryFlipped:YES];
            [_layerRoot setBackgroundColor:[color(0.07,0.11,0.16) CGColor]];
            for (NSUInteger index=0; index<MXStudioSpectrumBins+2; ++index) {
                CALayer *bar = [[CALayer alloc] init];
                [bar setBackgroundColor:[(index<2 ? color(0.25,0.82,0.66) : color(0.39,0.66,0.96)) CGColor]];
                [bar setCornerRadius:1];
                [_layerRoot addSublayer:bar]; [_signalLayers addObject:bar]; [bar release];
            }
        }
        // Supplying the layer before wantsLayer makes this a layer-hosting view.
        [_layerHost setLayer:_layerRoot]; [_layerHost setWantsLayer:YES];
        CGFloat width=NSWidth([_layerHost bounds]), height=NSHeight([_layerHost bounds]);
        CGFloat scale=[[self window] backingScaleFactor];
        if (!isfinite(scale) || scale<=0) { [self setLayerStatus:@"invalid-backing-scale"]; return; }
        [CATransaction begin]; transaction=YES; [CATransaction setDisableActions:YES];
        [_layerRoot setBounds:CGRectMake(0,0,width,height)];
        [_layerRoot setContentsScale:scale];
        for (NSUInteger index=0; index<[_signalLayers count]; ++index) {
            CALayer *bar=[_signalLayers objectAtIndex:index];
            double magnitude=_analysisValid ? (index==0 ? _peak*_displayScale : (index==1 ? _rms*_displayScale : _spectrum[index-2])) : 0;
            CGFloat fraction=(CGFloat)fmax(0,fmin(1,magnitude/2));
            CGFloat x,barWidth;
            if (index<2) { x=8+index*23; barWidth=16; }
            else {
                barWidth=fmax(0.5,(width-70)/MXStudioSpectrumBins-1);
                x=65+(index-2)*(width-70)/MXStudioSpectrumBins;
            }
            [bar setFrame:CGRectMake(x,height*(1-fraction),barWidth,height*fraction)];
            [bar setContentsScale:scale];
            [bar setOpacity:_analysisValid ? 0.85 : 0];
            if (index==0) [bar setBackgroundColor:[(_peak>1 ? color(0.95,0.49,0.28) : color(0.25,0.82,0.66)) CGColor]];
        }
        [self setLayerStatus:[self layerTreeReady] ? @"prepared-model" : @"unavailable"];
    } @catch (id exception) {
        (void)exception; [self setLayerStatus:@"exception"];
    } @finally {
        if (transaction) [CATransaction commit];
    }
    [self setNeedsDisplay:YES];
}
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; [self updateBacking]; }
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    [_layerHost setFrame:NSMakeRect(200,28,fmax(100,size.width-212),72)];
    [self updateBacking];
}
- (void)setProject:(MXStudioProject *)project selectedTrack:(NSInteger)track
{
    [project retain]; [_project release]; _project=project;
    NSUInteger count=[[_project tracks] count];
    _selected=track>=0 && (NSUInteger)track<count ? track : 0;
    _analysisValid=NO;
    _previewIsAudio=NO;
    _displayScale=1;
    [_previewSource release]; _previewSource=[@"Generated tone preview" copy];
    _rms=NAN; _peak=NAN; memset(_spectrum,0,sizeof(_spectrum));
    if (count) {
        NSDictionary *value=[[_project tracks] objectAtIndex:(NSUInteger)_selected];
        if ([value objectForKey:@"mediaPath"]) {
            [_previewSource release]; _previewSource=[@"Media reference · no rendered buffer" copy];
            memset(_samples,0,sizeof(_samples));
        } else {
            double gain=[[value objectForKey:@"mute"] boolValue] ? 0 : [[value objectForKey:@"gain"] doubleValue];
            double frequency=[[value objectForKey:@"frequency"] doubleValue];
            for (size_t i=0;i<MXStudioScopeFrames;++i)
                _samples[i]=(float)(gain*MXStudioSampleAt(frequency,[_project sampleRate],i));
            _analysisValid=MXStudioPreviewAnalysis(_samples,_spectrum,&_rms,&_peak);
        }
    }
    [self updateBacking]; [self setNeedsDisplay:YES];
}
- (BOOL)setAudioPreviewSamples:(const float *)samples count:(NSUInteger)count source:(NSString *)source
{
    if (!samples || count != MXStudioScopeFrames || ![source isKindOfClass:[NSString class]] ||
        [source length] == 0 || [source length] > 128)
        return NO;
    double maximum=0, squareSum=0;
    for (NSUInteger i=0;i<count;++i) {
        if (!isfinite(samples[i])) return NO;
        maximum=fmax(maximum,fabs((double)samples[i]));
        /* Squaring 128 finite float values fits in double without overflow. */
        squareSum+=(double)samples[i]*(double)samples[i];
    }
    double scale=maximum>2 ? 2/maximum : 1;
    float scaled[MXStudioScopeFrames], spectrum[MXStudioSpectrumBins];
    for (NSUInteger i=0;i<count;++i) scaled[i]=(float)((double)samples[i]*scale);
    double rms, peak;
    if (!MXStudioPreviewAnalysis(scaled,spectrum,&rms,&peak))
        return NO;
    /* These fixed-size copies finish before publishing the new label/state. */
    memcpy(_samples,samples,sizeof(_samples)); memcpy(_spectrum,spectrum,sizeof(_spectrum));
    _rms=sqrt(squareSum/count); _peak=maximum; _displayScale=scale;
    _analysisValid=YES; _previewIsAudio=YES; ++_audioPreviewUpdates;
    NSString *label=[source copy]; [_previewSource release]; _previewSource=label;
    [self updateBacking]; [self setNeedsDisplay:YES];
    return YES;
}
- (void)clearAudioPreviewWithSource:(NSString *)source
{
    NSString *label=([source isKindOfClass:[NSString class]] && [source length]>0 && [source length]<=128)
        ? [source copy] : [@"No current audio buffer" copy];
    [_previewSource release]; _previewSource=label;
    _analysisValid=NO; _previewIsAudio=NO; _displayScale=1; _rms=NAN; _peak=NAN;
    memset(_samples,0,sizeof(_samples)); memset(_spectrum,0,sizeof(_spectrum));
    [self updateBacking]; [self setNeedsDisplay:YES];
}
- (void)setTimelineViewport:(NSRect)rect documentSize:(NSSize)size
{
    _timelineVisible=rect; _timelineSize=size; ++_viewportUpdates;
    [self setNeedsDisplay:YES];
}
- (void)drawRect:(NSRect)dirty
{
    ++_draws; _overviewElements=0;
    [color(0.07,0.11,0.16) setFill]; [NSBezierPath fillRect:dirty];
    text(_previewIsAudio ? @"128 AUDIO SAMPLES" : @"128-SAMPLE PREVIEW",NSMakeRect(10,7,180,17),9,color(0.66,0.74,0.81));
    text(@"PEAK  RMS",NSMakeRect(204,7,64,17),9,color(0.66,0.74,0.81));
    NSString *sourceLabel=_previewIsAudio ? [NSString stringWithFormat:@"%@ · display ×%.3g",_previewSource,_displayScale] : _previewSource;
    text(sourceLabel,NSMakeRect(275,7,fmax(200,NSWidth([self bounds])-285),17),9,color(0.66,0.74,0.81));
    if (_analysisValid) {
        NSBezierPath *path=[NSBezierPath bezierPath]; [path setLineWidth:1];
        for (NSUInteger i=0;i<MXStudioScopeFrames;++i) {
            NSPoint point=NSMakePoint(10+178.0*i/(MXStudioScopeFrames-1),62-_samples[i]*_displayScale*16);
            if (i) [path lineToPoint:point]; else [path moveToPoint:point];
        }
        [color(0.25,0.82,0.74) setStroke]; [path stroke];
        text([NSString stringWithFormat:@"Peak %.3g · RMS %.3g",_peak,_rms],
             NSMakeRect(10,84,185,16),9,color(0.72,0.79,0.84));
    }
    if (![self layerTreeReady])
        text([NSString stringWithFormat:@"Layers: %@",_layerStatus],NSMakeRect(280,50,260,30),11,color(0.98,0.65,0.27));
    NSRect overview=NSMakeRect(10,113,fmax(1,NSWidth([self bounds])-20),43);
    if (NSIntersectsRect(dirty,overview)) {
        [color(0.13,0.20,0.27) setFill]; [NSBezierPath fillRect:overview];
        NSUInteger tracks=[[_project tracks] count];
        if (tracks && _timelineSize.width>0 && _timelineSize.height>0) {
            for (NSUInteger track=0;track<tracks;++track) {
                NSBezierPath *tiles=[NSBezierPath bezierPath];
                CGFloat y=NSMinY(overview)+NSHeight(overview)*track/tracks;
                CGFloat h=fmax(0.3,NSHeight(overview)/tracks-0.5);
                for (NSUInteger clip=0;clip<MXStudioClipsPerTrack;++clip) {
                    CGFloat x=NSMinX(overview)+NSWidth(overview)*clip/MXStudioClipsPerTrack;
                    [tiles appendBezierPathWithRect:NSMakeRect(x,y,NSWidth(overview)*0.85/MXStudioClipsPerTrack,h)];
                    ++_overviewElements;
                }
                [(track==(NSUInteger)_selected ? color(0.23,0.73,0.67) : color(0.31,0.42,0.52)) setFill]; [tiles fill];
            }
            CGFloat x=NSMinX(overview)+NSWidth(overview)*NSMinX(_timelineVisible)/_timelineSize.width;
            CGFloat y=NSMinY(overview)+NSHeight(overview)*NSMinY(_timelineVisible)/_timelineSize.height;
            NSRect visible=NSIntersectionRect(overview,NSMakeRect(x,y,
                NSWidth(overview)*NSWidth(_timelineVisible)/_timelineSize.width,
                NSHeight(overview)*NSHeight(_timelineVisible)/_timelineSize.height));
            [color(0.98,0.71,0.34) setStroke];
            NSBezierPath *selection=[NSBezierPath bezierPathWithRect:visible];
            [selection setLineWidth:1.5]; [selection stroke];
        }
    }
    text(@"OVERVIEW · visible region outlined",NSMakeRect(10,158,300,15),8,color(0.66,0.74,0.81));
}
- (NSDictionary *)observations
{
    NSRect logical=NSMakeRect(0,0,100,100);
    NSRect backing=[self convertRectToBacking:logical];
    NSRect restored=[self convertRectFromBacking:backing];
    return @{ @"schema_version":@1, @"kind":@"maclinx.studio.graphics",
        @"layer_state":_layerStatus, @"layer_model_ready":@([self layerTreeReady]),
        @"layer_count":@([[_layerRoot sublayers] count]),
        @"layer_evidence":@"model-state-only", @"analysis_valid":@(_analysisValid),
        @"preview_source":_previewSource, @"preview_is_audio_buffer":@(_previewIsAudio),
        @"display_scale":number(_displayScale), @"spectrum_uses_display_scale":@YES,
        @"audio_buffer_updates":@(_audioPreviewUpdates),
        @"preview_frames":@(MXStudioScopeFrames), @"spectrum_bins":@(MXStudioSpectrumBins),
        @"preview_rms":number(_rms), @"preview_peak":number(_peak),
        @"appkit_draw_calls":@(_draws), @"overview_elements_last_draw":@(_overviewElements),
        @"viewport_updates":@(_viewportUpdates),
        @"window_backing_scale":number([[self window] backingScaleFactor]),
        @"logical_width":@100, @"backing_width":number(NSWidth(backing)),
        @"backing_height":number(NSHeight(backing)),
        @"roundtrip_width":number(NSWidth(restored)), @"roundtrip_height":number(NSHeight(restored)),
        @"viewport_x":number(NSMinX(_timelineVisible)), @"viewport_y":number(NSMinY(_timelineVisible)),
        @"document_width":number(_timelineSize.width), @"document_height":number(_timelineSize.height) };
}
@end
