/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original versioned project model; contracts and provenance in PROJECT.md.
 */
#import "StudioProject.h"
#import <Foundation/NSArray.h>
#import <Foundation/NSData.h>
#import <Foundation/NSDictionary.h>
#import <Foundation/NSError.h>
#import <Foundation/NSFileManager.h>
#import <Foundation/NSPropertyList.h>
#import <Foundation/NSStream.h>
#import <Foundation/NSString.h>
#import <Foundation/NSURL.h>
#import <Foundation/NSValue.h>
#import <CoreFoundation/CFNumber.h>

#include <math.h>
#include <stdint.h>

NSString * const MXStudioProjectErrorDomain = @"org.maclinx.studio.project.error";
static NSString * const ProjectFormat = @"org.maclinx.studio.project";
static const NSUInteger MaximumFileBytes = 1024 * 1024;

static BOOL project_error(NSError **error, MXStudioProjectErrorCode code, NSString *description)
{
    if (error)
        *error = [NSError errorWithDomain:MXStudioProjectErrorDomain code:code
            userInfo:[NSDictionary dictionaryWithObject:description forKey:NSLocalizedDescriptionKey]];
    return NO;
}

static BOOL file_url(NSURL *url, NSError **error)
{
    if (![url isKindOfClass:[NSURL class]] || ![url isFileURL])
        return project_error(error, MXStudioProjectInvalidURL, @"A project requires a local file URL.");
    return YES;
}

static BOOL finite_number(id value, double *number)
{
    if (![value isKindOfClass:[NSNumber class]] || CFGetTypeID((CFTypeRef)value) != CFNumberGetTypeID())
        return NO;
    *number = [value doubleValue];
    return isfinite(*number);
}

static BOOL regular_input_file(NSURL *url, NSError **error)
{
    NSDictionary *attributes = [[NSFileManager defaultManager] attributesOfItemAtPath:[url path] error:error];
    if (!attributes)
        return NO; /* Preserve the native attribute error, including a missing file. */
    if (![[attributes objectForKey:NSFileType] isEqual:NSFileTypeRegular])
        return project_error(error, MXStudioProjectNotRegularFile, @"Projects must be read from regular files.");
    /* The path can change after this check; filesystem I/O has no time bound. */
    return YES;
}

static NSData *read_bounded_data(NSURL *url, NSError **error)
{
    NSInputStream *input = [NSInputStream inputStreamWithURL:url];
    if (!input) {
        project_error(error, MXStudioProjectReadFailure, @"Unable to create a project input stream.");
        return nil;
    }
    NSMutableData *bytes = [NSMutableData data];
    [input open];
    for (;;) {
        uint8_t buffer[4096];
        NSUInteger remaining = MaximumFileBytes - [bytes length];
        NSUInteger requested = MIN(sizeof(buffer), remaining + 1);
        NSInteger count = [input read:buffer maxLength:requested];
        if (count < 0 || (count == 0 && [input streamStatus] == NSStreamStatusError)) {
            /* Preserve the native error even if closing releases stream state. */
            NSError *cause = [[[input streamError] retain] autorelease];
            [input close];
            if (cause) {
                if (error)
                    *error = cause;
            } else {
                project_error(error, MXStudioProjectReadFailure, @"The project input stream failed without an error object.");
            }
            return nil;
        }
        if (count == 0)
            break;
        if ((NSUInteger)count > remaining) {
            [input close];
            project_error(error, MXStudioProjectFileTooLarge, @"Project files must not exceed 1 MiB.");
            return nil;
        }
        [bytes appendBytes:buffer length:(NSUInteger)count];
    }
    [input close];
    return bytes;
}

static BOOL validate_document(id document, NSArray **tracks, double *duration, double *sampleRate, NSError **error)
{
    if (![document isKindOfClass:[NSDictionary class]] || [document count] != 5)
        return project_error(error, MXStudioProjectInvalidDocument, @"A project must contain exactly format, version, duration, sampleRate and tracks.");
    id format = [document objectForKey:@"format"];
    if (![format isKindOfClass:[NSString class]] || ![format isEqualToString:ProjectFormat])
        return project_error(error, MXStudioProjectInvalidDocument, @"The document is not a Maclinx Studio project.");
    id version = [document objectForKey:@"version"];
    double numericVersion;
    if (!finite_number(version, &numericVersion) || CFNumberIsFloatType((CFNumberRef)version))
        return project_error(error, MXStudioProjectInvalidDocument, @"The project version must be an integer, not a boolean or real value.");
    if (numericVersion != 1.0 || [version unsignedLongLongValue] != 1)
        return project_error(error, MXStudioProjectUnsupportedVersion, @"This reader supports only project version 1.");
    if (!finite_number([document objectForKey:@"duration"], duration) || *duration < 0.01 || *duration > 600.0)
        return project_error(error, MXStudioProjectInvalidDocument, @"Duration must be finite and between 0.01 and 600 seconds.");
    if (!finite_number([document objectForKey:@"sampleRate"], sampleRate) || *sampleRate < 8000.0 || *sampleRate > 192000.0)
        return project_error(error, MXStudioProjectInvalidDocument, @"Sample rate must be finite and between 8000 and 192000 Hz.");
    id sourceTracks = [document objectForKey:@"tracks"];
    if (![sourceTracks isKindOfClass:[NSArray class]] || [sourceTracks count] < 1 || [sourceTracks count] > 64)
        return project_error(error, MXStudioProjectInvalidDocument, @"A project must contain between 1 and 64 tracks.");
    NSMutableArray *normalized = [NSMutableArray arrayWithCapacity:[sourceTracks count]];
    for (id track in sourceTracks) {
        if (![track isKindOfClass:[NSDictionary class]] || [track count] != 5)
            return project_error(error, MXStudioProjectInvalidDocument, @"Each track requires exactly name, frequency, gain, pan and mute.");
        id name = [track objectForKey:@"name"];
        double frequency, gain, pan;
        id mute = [track objectForKey:@"mute"];
        if (![name isKindOfClass:[NSString class]] || [name length] < 1 || [name length] > 128)
            return project_error(error, MXStudioProjectInvalidDocument, @"Track names must contain 1 to 128 UTF-16 code units.");
        if (!finite_number([track objectForKey:@"frequency"], &frequency) || frequency < 1.0 || frequency > 20000.0 || frequency >= *sampleRate * 0.5)
            return project_error(error, MXStudioProjectInvalidDocument, @"Track frequency must be between 1 and 20000 Hz and below half the sample rate.");
        if (!finite_number([track objectForKey:@"gain"], &gain) || gain < 0.0 || gain > 2.0 ||
            !finite_number([track objectForKey:@"pan"], &pan) || pan < -1.0 || pan > 1.0)
            return project_error(error, MXStudioProjectInvalidDocument, @"Track gain must be finite in [0, 2] and pan finite in [-1, 1].");
        if (![mute isKindOfClass:[NSNumber class]] || CFGetTypeID((CFTypeRef)mute) != CFBooleanGetTypeID())
            return project_error(error, MXStudioProjectInvalidDocument, @"Track mute must be a property-list boolean.");
        NSDictionary *copy = [NSDictionary dictionaryWithObjectsAndKeys:
            [[name copy] autorelease], @"name", [NSNumber numberWithDouble:frequency], @"frequency",
            [NSNumber numberWithDouble:gain], @"gain", [NSNumber numberWithDouble:pan], @"pan",
            [NSNumber numberWithBool:[mute boolValue]], @"mute", nil];
        [normalized addObject:copy];
    }
    *tracks = [NSArray arrayWithArray:normalized];
    return YES;
}

@interface MXStudioProject ()
- (instancetype)initWithTracks:(NSArray *)tracks duration:(double)duration sampleRate:(double)sampleRate;
@end

@implementation MXStudioProject
- (instancetype)initWithTracks:(NSArray *)tracks duration:(double)duration sampleRate:(double)sampleRate
{
    self = [super init];
    if (self) {
        _tracks = [tracks copy];
        _duration = duration;
        _sampleRate = sampleRate;
    }
    return self;
}

- (instancetype)init
{
    NSMutableArray *tracks = [NSMutableArray arrayWithCapacity:8];
    for (NSUInteger index = 0; index < 8; ++index) {
        [tracks addObject:[NSDictionary dictionaryWithObjectsAndKeys:
            [NSString stringWithFormat:@"Track %lu", (unsigned long)index + 1], @"name",
            [NSNumber numberWithDouble:220.0 + 55.0 * index], @"frequency",
            [NSNumber numberWithDouble:0.1], @"gain", [NSNumber numberWithDouble:0.0], @"pan",
            [NSNumber numberWithBool:NO], @"mute", nil]];
    }
    return [self initWithTracks:tracks duration:8.0 sampleRate:48000.0];
}

- (void)dealloc
{
    [_tracks release];
    [super dealloc];
}

- (NSArray *)tracks { return _tracks; }
- (double)duration { return _duration; }
- (double)sampleRate { return _sampleRate; }

- (BOOL)setGain:(double)gain pan:(double)pan forTrack:(NSUInteger)index error:(NSError **)error
{
    if (error)
        *error = nil;
    if (index >= [_tracks count] || !isfinite(gain) || gain < 0.0 || gain > 2.0 ||
        !isfinite(pan) || pan < -1.0 || pan > 1.0)
        return project_error(error, MXStudioProjectInvalidValue, @"Select an existing track, gain in [0, 2] and pan in [-1, 1]; values must be finite.");
    NSMutableDictionary *changed = [[_tracks objectAtIndex:index] mutableCopy];
    [changed setObject:[NSNumber numberWithDouble:gain] forKey:@"gain"];
    [changed setObject:[NSNumber numberWithDouble:pan] forKey:@"pan"];
    NSDictionary *replacement = [[NSDictionary alloc] initWithDictionary:changed];
    [changed release];
    NSMutableArray *updated = [_tracks mutableCopy];
    [updated replaceObjectAtIndex:index withObject:replacement];
    [replacement release];
    NSArray *snapshot = [[NSArray alloc] initWithArray:updated];
    [updated release];
    [_tracks release];
    _tracks = snapshot;
    return YES;
}

- (NSDictionary *)propertyListRepresentation
{
    return [NSDictionary dictionaryWithObjectsAndKeys:
        ProjectFormat, @"format", [NSNumber numberWithInteger:1], @"version",
        [NSNumber numberWithDouble:_duration], @"duration",
        [NSNumber numberWithDouble:_sampleRate], @"sampleRate", _tracks, @"tracks", nil];
}

- (BOOL)writeToURL:(NSURL *)url error:(NSError **)error
{
    if (error)
        *error = nil;
    if (!file_url(url, error))
        return NO;
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:[self propertyListRepresentation]
        format:NSPropertyListXMLFormat_v1_0 options:0 error:error];
    if (!data)
        return NO; /* Preserve the serializer's error unchanged. */
    return [data writeToURL:url options:NSDataWritingAtomic error:error];
}

+ (instancetype)readFromURL:(NSURL *)url error:(NSError **)error
{
    if (error)
        *error = nil;
    if (!file_url(url, error))
        return nil;
    if (!regular_input_file(url, error))
        return nil;
    NSData *data = read_bounded_data(url, error);
    if (!data)
        return nil;
    NSPropertyListFormat format = 0;
    id document = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable
        format:&format error:error];
    if (!document)
        return nil; /* Preserve the parser's error unchanged. */
    if (format != NSPropertyListXMLFormat_v1_0 && format != NSPropertyListBinaryFormat_v1_0) {
        project_error(error, MXStudioProjectInvalidDocument, @"Projects must use XML or binary property-list encoding.");
        return nil;
    }
    NSArray *tracks;
    double duration, sampleRate;
    if (!validate_document(document, &tracks, &duration, &sampleRate, error))
        return nil;
    return [[[self alloc] initWithTracks:tracks duration:duration sampleRate:sampleRate] autorelease];
}
@end
