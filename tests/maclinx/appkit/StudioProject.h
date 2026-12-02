/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original model for the Maclinx Studio reference workload. See PROJECT.md.
 */
#import <Foundation/NSObject.h>
#import <Foundation/NSObjCRuntime.h>

@class NSArray, NSDictionary, NSError, NSString, NSURL;

FOUNDATION_EXPORT NSString * const MXStudioProjectErrorDomain;

typedef NS_ENUM(NSInteger, MXStudioProjectErrorCode) {
    MXStudioProjectInvalidValue = 1,
    MXStudioProjectUnsupportedVersion = 2,
    MXStudioProjectInvalidDocument = 3,
    MXStudioProjectFileTooLarge = 4,
    MXStudioProjectInvalidURL = 5,
    MXStudioProjectReadFailure = 6,
    MXStudioProjectNotRegularFile = 7
};

@interface MXStudioProject : NSObject {
@private
    NSArray *_tracks;
    double _duration;
    double _sampleRate;
}

/* Eight tracks named Track 1..8; 8 seconds, 48000 Hz. Gain 0.1, pan 0,
 * mute NO, frequencies 220 + 55 * index Hz. All returned containers are
 * immutable snapshots. Call mutations on the owning UI/control thread.
 */
- (instancetype)init;
- (NSArray *)tracks;
- (double)duration;
- (double)sampleRate;

/* Finite gain in [0, 2], pan in [-1, 1], and an existing track are required.
 * Failure leaves the entire project unchanged. NSError is optional; when
 * supplied it is cleared on success and populated on failure.
 */
- (BOOL)setGain:(double)gain pan:(double)pan forTrack:(NSUInteger)index error:(NSError **)error;

/* Optional external media reference. A nonnil path must be absolute, losslessly
 * UTF-8 encodable, 1..4096 bytes, and contain no NUL. nil removes the reference.
 * Files are not opened here: missing media remains a reference for the caller
 * to report explicitly. Invalid input preserves every prior snapshot.
 */
- (BOOL)setMediaPath:(NSString *)path forTrack:(NSUInteger)index error:(NSError **)error;

/* File URLs only; reads require a regular-file attribute check before opening.
 * This path check is not race-free and provides no elapsed I/O time guarantee.
 * Native Foundation parsing/I/O errors are preserved.
 * Writes use NSDataWritingAtomic. readFromURL returns an autoreleased object
 * under manual reference counting. Snapshots use version 1 without media and
 * version 2 when any track has mediaPath; the reader accepts both versions.
 */
- (BOOL)writeToURL:(NSURL *)url error:(NSError **)error;
+ (instancetype)readFromURL:(NSURL *)url error:(NSError **)error;
- (NSDictionary *)propertyListRepresentation;
@end
