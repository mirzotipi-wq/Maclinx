/* SPDX-License-Identifier: GPL-3.0-or-later */
#import <AppKit/NSView.h>
#include "StudioGraphics.h"

@class MXStudioProject, CALayer, NSMutableArray, NSString, NSDictionary;

@interface MXStudioGraphicsView : NSView {
    MXStudioProject *_project;
    NSInteger _selected;
    NSView *_layerHost;
    CALayer *_layerRoot;
    NSMutableArray *_signalLayers;
    NSString *_layerStatus;
    float _samples[MXStudioScopeFrames], _spectrum[MXStudioSpectrumBins];
    double _rms, _peak;
    BOOL _analysisValid;
    NSRect _timelineVisible;
    NSSize _timelineSize;
    NSUInteger _draws, _overviewElements, _viewportUpdates;
}
- (void)setProject:(MXStudioProject *)project selectedTrack:(NSInteger)track;
- (void)setTimelineViewport:(NSRect)rect documentSize:(NSSize)size;
- (void)updateBacking;
- (BOOL)analysisValid;
- (BOOL)layerTreeReady;
- (NSInteger)selectedTrack;
- (NSUInteger)drawCount;
- (NSUInteger)overviewElementCount;
- (NSUInteger)viewportUpdateCount;
- (NSRect)timelineViewport;
- (NSDictionary *)observations;
@end
