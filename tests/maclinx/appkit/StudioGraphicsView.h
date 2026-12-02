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
    NSString *_previewSource;
    float _samples[MXStudioScopeFrames], _spectrum[MXStudioSpectrumBins];
    double _rms, _peak, _displayScale;
    BOOL _analysisValid;
    BOOL _previewIsAudio;
    NSRect _timelineVisible;
    NSSize _timelineSize;
    NSUInteger _draws, _overviewElements, _viewportUpdates;
    NSUInteger _audioPreviewUpdates;
}
- (void)setProject:(MXStudioProject *)project selectedTrack:(NSInteger)track;
/* UI thread only. Copies exactly 128 finite mono samples; no engine storage is
 * retained. Large signals scale only the display/DFT input, with the factor
 * reported explicitly and the original RMS/peak retained. No audio is altered.
 * Source describes the buffer, not audible output. Rejection preserves state. */
- (BOOL)setAudioPreviewSamples:(const float *)samples count:(NSUInteger)count source:(NSString *)source;
- (void)clearAudioPreviewWithSource:(NSString *)source;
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
