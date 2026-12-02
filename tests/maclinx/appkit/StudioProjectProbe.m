/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original project model contracts. No application files or external fixtures.
 */
#import "StudioProject.h"
#import <Foundation/NSArray.h>
#import <Foundation/NSAutoreleasePool.h>
#import <Foundation/NSData.h>
#import <Foundation/NSDictionary.h>
#import <Foundation/NSError.h>
#import <Foundation/NSException.h>
#import <Foundation/NSFileManager.h>
#import <Foundation/NSPathUtilities.h>
#import <Foundation/NSPropertyList.h>
#import <Foundation/NSString.h>
#import <Foundation/NSURL.h>
#import <Foundation/NSValue.h>

#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned assertions, failures;

static void check(BOOL condition, const char *name)
{
    ++assertions;
    if (!condition)
        ++failures;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
}

static void watchdog(int signal_number)
{
    (void)signal_number;
    static const char message[] = "FAIL studio-project watchdog_timeout\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

static BOOL model_error(NSError *error, NSInteger code)
{
    return error && [[error domain] isEqualToString:MXStudioProjectErrorDomain] && [error code] == code;
}

static BOOL same_error(NSError *left, NSError *right)
{
    return left && right && [[left domain] isEqualToString:[right domain]] && [left code] == [right code];
}

static NSDictionary *root_changed(NSDictionary *base, NSString *key, id value)
{
    NSMutableDictionary *copy = [[base mutableCopy] autorelease];
    [copy setObject:value forKey:key];
    return copy;
}

static NSDictionary *track_changed(NSDictionary *base, NSString *key, id value)
{
    NSMutableArray *tracks = [[[base objectForKey:@"tracks"] mutableCopy] autorelease];
    NSMutableDictionary *track = [[[tracks objectAtIndex:0] mutableCopy] autorelease];
    [track setObject:value forKey:key];
    [tracks replaceObjectAtIndex:0 withObject:track];
    return root_changed(base, @"tracks", tracks);
}

static void reject_document(id document, NSURL *url, NSInteger code, const char *name)
{
    NSError *error = nil;
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:document
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    BOOL written = data && [data writeToURL:url options:NSDataWritingAtomic error:&error];
    check(written, "project.rejection_fixture_written");
    if (!written)
        return;
    MXStudioProject *project = [MXStudioProject readFromURL:url error:&error];
    check(project == nil && model_error(error, code), name);
}

static void defaults_and_updates(MXStudioProject *project)
{
    check([[project tracks] count] == 8 && [project duration] == 8.0 && [project sampleRate] == 48000.0,
          "project.default_dimensions");
    BOOL expectedTracks = [[project tracks] count] == 8;
    for (NSUInteger index = 0; index < [[project tracks] count]; ++index) {
        NSDictionary *track = [[project tracks] objectAtIndex:index];
        expectedTracks = expectedTracks &&
            [[track objectForKey:@"name"] isEqualToString:[NSString stringWithFormat:@"Track %lu", (unsigned long)index + 1]] &&
            [[track objectForKey:@"frequency"] doubleValue] == 220.0 + 55.0 * index &&
            [[track objectForKey:@"gain"] doubleValue] == 0.1 &&
            [[track objectForKey:@"pan"] doubleValue] == 0.0 && ![[track objectForKey:@"mute"] boolValue];
    }
    check(expectedTracks, "project.named_default_track_values");
    NSDictionary *before = [[project propertyListRepresentation] retain];
    NSArray *oldTracks = [[project tracks] retain];
    NSError *error = [NSError errorWithDomain:@"original-sentinel" code:91 userInfo:nil];
    check([project setGain:1.25 pan:-0.4 forTrack:3 error:&error] && error == nil, "project.valid_update_clears_error");
    NSDictionary *changed = [[project tracks] objectAtIndex:3];
    check([[changed objectForKey:@"gain"] doubleValue] == 1.25 && [[changed objectForKey:@"pan"] doubleValue] == -0.4,
          "project.updated_track_values");
    check([[[oldTracks objectAtIndex:3] objectForKey:@"gain"] doubleValue] == 0.1 &&
          [[[[before objectForKey:@"tracks"] objectAtIndex:3] objectForKey:@"pan"] doubleValue] == 0.0,
          "project.earlier_snapshots_remain_unchanged");
    [oldTracks release];
    [before release];
    NSDictionary *stable = [[project propertyListRepresentation] retain];
    const struct { double gain, pan; NSUInteger index; } invalid[] = {
        {NAN, 0, 0}, {INFINITY, 0, 0}, {-0.001, 0, 0}, {2.001, 0, 0},
        {1, NAN, 0}, {1, INFINITY, 0}, {1, -1.001, 0}, {1, 1.001, 0},
        {1, 0, 8}, {1, 0, (NSUInteger)-1}
    };
    for (NSUInteger index = 0; index < sizeof(invalid) / sizeof(invalid[0]); ++index) {
        error = nil;
        BOOL accepted = [project setGain:invalid[index].gain pan:invalid[index].pan forTrack:invalid[index].index error:&error];
        check(!accepted && model_error(error, MXStudioProjectInvalidValue) &&
              [[project propertyListRepresentation] isEqualToDictionary:stable], "project.invalid_update_preserves_state");
    }
    check(![project setGain:NAN pan:0 forTrack:0 error:NULL] &&
          [[project propertyListRepresentation] isEqualToDictionary:stable], "project.optional_error_pointer");
    [stable release];
    check([project setGain:0 pan:-1 forTrack:0 error:&error] &&
          [project setGain:2 pan:1 forTrack:7 error:&error], "project.accepts_mixer_boundaries");
}

static void serialization(MXStudioProject *project, NSURL *directory)
{
    NSURL *url = [directory URLByAppendingPathComponent:@"roundtrip.mxstudio"];
    NSError *error = nil;
    check([project writeToURL:url error:&error] && error == nil, "project.atomic_write");
    MXStudioProject *read = [MXStudioProject readFromURL:url error:&error];
    check(read != nil && error == nil &&
          [[read propertyListRepresentation] isEqualToDictionary:[project propertyListRepresentation]],
          "project.serialize_reload_equivalence");
    NSDictionary *loadedSnapshot = [[read propertyListRepresentation] retain];
    check([project setGain:0.8 pan:0.2 forTrack:1 error:&error] &&
          [[read propertyListRepresentation] isEqualToDictionary:loadedSnapshot], "project.reloaded_instances_are_independent");
    [loadedSnapshot release];
    check([project writeToURL:url error:NULL], "project.atomic_replacement_existing_file");
    read = [MXStudioProject readFromURL:url error:NULL];
    check(read && [[read propertyListRepresentation] isEqualToDictionary:[project propertyListRepresentation]],
          "project.replacement_reload");

    NSURL *missingParent = [[directory URLByAppendingPathComponent:@"missing-parent" isDirectory:YES]
                            URLByAppendingPathComponent:@"project.mxstudio"];
    NSError *nativeError = nil;
    NSData *original = [@"original" dataUsingEncoding:NSUTF8StringEncoding];
    BOOL nativeWrite = [original writeToURL:missingParent options:NSDataWritingAtomic error:&nativeError];
    BOOL modelWrite = [project writeToURL:missingParent error:&error];
    check(!nativeWrite && !modelWrite && same_error(error, nativeError), "project.preserves_native_write_error");
    NSURL *network = [NSURL URLWithString:@"https://example.invalid/project.mxstudio"];
    check(![project writeToURL:network error:&error] && model_error(error, MXStudioProjectInvalidURL),
          "project.rejects_network_write_url");
    check([MXStudioProject readFromURL:network error:&error] == nil && model_error(error, MXStudioProjectInvalidURL),
          "project.rejects_network_read_url_without_access");
    check([MXStudioProject readFromURL:nil error:NULL] == nil && ![project writeToURL:nil error:NULL],
          "project.rejects_nil_urls");
}

static void schema_rejections(MXStudioProject *project, NSURL *directory)
{
    NSDictionary *base = [project propertyListRepresentation];
    NSURL *url = [directory URLByAppendingPathComponent:@"invalid.mxstudio"];
    reject_document([NSArray array], url, MXStudioProjectInvalidDocument, "project.rejects_non_dictionary_root");
    reject_document(root_changed(base, @"extra", @"not-in-version-one"), url, MXStudioProjectInvalidDocument, "project.rejects_extra_root_fields");
    reject_document(root_changed(base, @"format", @"unrelated-format"), url, MXStudioProjectInvalidDocument, "project.rejects_foreign_format");
    reject_document(root_changed(base, @"version", [NSNumber numberWithInteger:99]), url, MXStudioProjectUnsupportedVersion, "project.rejects_unknown_version");
    reject_document(root_changed(base, @"version", [NSNumber numberWithBool:YES]), url, MXStudioProjectInvalidDocument, "project.rejects_boolean_version");
    reject_document(root_changed(base, @"version", [NSNumber numberWithDouble:1.0]), url, MXStudioProjectInvalidDocument, "project.rejects_real_version");
    NSMutableDictionary *missing = [[base mutableCopy] autorelease];
    [missing removeObjectForKey:@"tracks"];
    reject_document(missing, url, MXStudioProjectInvalidDocument, "project.rejects_missing_tracks");
    reject_document(root_changed(base, @"duration", [NSNumber numberWithDouble:NAN]), url, MXStudioProjectInvalidDocument, "project.rejects_nonfinite_duration");
    reject_document(root_changed(base, @"duration", [NSNumber numberWithDouble:600.01]), url, MXStudioProjectInvalidDocument, "project.rejects_long_duration");
    reject_document(root_changed(base, @"duration", [NSNumber numberWithDouble:0.0]), url, MXStudioProjectInvalidDocument, "project.rejects_zero_duration");
    reject_document(root_changed(base, @"sampleRate", [NSNumber numberWithDouble:7999.0]), url, MXStudioProjectInvalidDocument, "project.rejects_low_sample_rate");
    reject_document(root_changed(base, @"sampleRate", [NSNumber numberWithDouble:192001.0]), url, MXStudioProjectInvalidDocument, "project.rejects_high_sample_rate");
    reject_document(root_changed(base, @"sampleRate", [NSNumber numberWithBool:YES]), url, MXStudioProjectInvalidDocument, "project.rejects_boolean_sample_rate");
    reject_document(root_changed(base, @"tracks", [NSArray array]), url, MXStudioProjectInvalidDocument, "project.rejects_empty_tracks");
    NSMutableArray *many = [NSMutableArray array];
    for (NSUInteger index = 0; index < 65; ++index)
        [many addObject:[[base objectForKey:@"tracks"] objectAtIndex:0]];
    reject_document(root_changed(base, @"tracks", many), url, MXStudioProjectInvalidDocument, "project.rejects_too_many_tracks");
    reject_document(track_changed(base, @"extra", @"unrecognized"), url, MXStudioProjectInvalidDocument, "project.rejects_extra_track_fields");
    reject_document(track_changed(base, @"name", @""), url, MXStudioProjectInvalidDocument, "project.rejects_empty_name");
    reject_document(track_changed(base, @"name", [@"x" stringByPaddingToLength:129 withString:@"x" startingAtIndex:0]),
                    url, MXStudioProjectInvalidDocument, "project.rejects_long_name");
    reject_document(track_changed(base, @"frequency", @"220"), url, MXStudioProjectInvalidDocument, "project.rejects_numeric_string");
    reject_document(track_changed(base, @"gain", [NSNumber numberWithBool:NO]), url, MXStudioProjectInvalidDocument, "project.rejects_boolean_gain");
    reject_document(track_changed(base, @"gain", [NSNumber numberWithDouble:2.01]), url, MXStudioProjectInvalidDocument, "project.rejects_out_of_range_gain");
    reject_document(track_changed(base, @"pan", [NSNumber numberWithDouble:-1.01]), url, MXStudioProjectInvalidDocument, "project.rejects_out_of_range_pan");
    reject_document(track_changed(base, @"frequency", [NSNumber numberWithDouble:INFINITY]), url, MXStudioProjectInvalidDocument, "project.rejects_infinite_frequency");
    reject_document(track_changed(base, @"frequency", [NSNumber numberWithDouble:20001]), url, MXStudioProjectInvalidDocument, "project.rejects_high_frequency");
    reject_document(track_changed(root_changed(base, @"sampleRate", [NSNumber numberWithDouble:8000]),
                                  @"frequency", [NSNumber numberWithDouble:4000]),
                    url, MXStudioProjectInvalidDocument, "project.rejects_nyquist_frequency");
    reject_document(track_changed(base, @"mute", [NSNumber numberWithInteger:0]), url, MXStudioProjectInvalidDocument, "project.rejects_numeric_mute");
}

static void media_references(NSURL *directory)
{
    MXStudioProject *project = [[[MXStudioProject alloc] init] autorelease];
    NSDictionary *versionOne = [[project propertyListRepresentation] retain];
    check([[[project propertyListRepresentation] objectForKey:@"version"] integerValue] == 1,
          "project.without_media_stays_version_one");
    NSString *missingPath = [[directory path] stringByAppendingPathComponent:@"missing-\u03b1-\U0001f3b5.wav"];
    check(![[NSFileManager defaultManager] fileExistsAtPath:missingPath], "project.media_reference_fixture_is_missing");
    NSMutableString *input = [[missingPath mutableCopy] autorelease];
    NSError *error = [NSError errorWithDomain:@"media-sentinel" code:1 userInfo:nil];
    check([project setMediaPath:input forTrack:2 error:&error] && error == nil,
          "project.missing_media_reference_is_preserved_without_open");
    [input appendString:@"-mutated-caller"];
    check([[[[project tracks] objectAtIndex:2] objectForKey:@"mediaPath"] isEqualToString:missingPath] &&
          [[[project propertyListRepresentation] objectForKey:@"version"] integerValue] == 2 &&
          [[[[versionOne objectForKey:@"tracks"] objectAtIndex:2] allKeys] count] == 5,
          "project.media_path_copied_and_old_snapshot_preserved");
    check([project setGain:1.75 pan:-0.25 forTrack:2 error:&error] &&
          [[[[project tracks] objectAtIndex:2] objectForKey:@"mediaPath"] isEqualToString:missingPath],
          "project.gain_pan_edit_preserves_media_reference");
    NSDictionary *mediaSnapshot = [[project propertyListRepresentation] retain];
    NSURL *url = [directory URLByAppendingPathComponent:@"media.mxstudio"];
    check([project writeToURL:url error:&error], "project.version_two_xml_written");
    MXStudioProject *read = [MXStudioProject readFromURL:url error:&error];
    check(read && error == nil && [[read propertyListRepresentation] isEqualToDictionary:mediaSnapshot],
          "project.version_two_missing_unicode_media_xml_roundtrip");
    NSData *binary = [NSPropertyListSerialization dataWithPropertyList:mediaSnapshot
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    BOOL written = binary && [binary writeToURL:url options:NSDataWritingAtomic error:&error];
    check(written, "project.version_two_binary_written");
    read = written ? [MXStudioProject readFromURL:url error:&error] : nil;
    check(read && error == nil && [[read propertyListRepresentation] isEqualToDictionary:mediaSnapshot],
          "project.version_two_missing_unicode_media_binary_roundtrip");

    unichar nulCharacters[] = {'/', 'a', 0, 'b'};
    NSString *embeddedNUL = [NSString stringWithCharacters:nulCharacters length:4];
    NSString *maximumPath = [@"/" stringByPaddingToLength:4096 withString:@"x" startingAtIndex:0];
    NSString *longPath = [maximumPath stringByAppendingString:@"x"];
    NSString *manyBytes = [@"/" stringByAppendingString:[@"\u00e9" stringByPaddingToLength:2048 withString:@"\u00e9" startingAtIndex:0]];
    NSArray *invalid = @[@"", @"relative.wav", @"file:///tmp/media.wav", embeddedNUL,
                         longPath, manyBytes, @42];
    for (id path in invalid) {
        error = nil;
        check(![project setMediaPath:path forTrack:2 error:&error] &&
              model_error(error, MXStudioProjectInvalidValue) &&
              [[project propertyListRepresentation] isEqualToDictionary:mediaSnapshot],
              "project.invalid_media_path_preserves_state");
    }
    check(![project setMediaPath:missingPath forTrack:8 error:&error] &&
          model_error(error, MXStudioProjectInvalidValue) &&
          ![project setMediaPath:nil forTrack:(NSUInteger)-1 error:NULL] &&
          [[project propertyListRepresentation] isEqualToDictionary:mediaSnapshot],
          "project.invalid_media_index_preserves_state");
    check(![project setMediaPath:@"relative.wav" forTrack:2 error:NULL] &&
          [[project propertyListRepresentation] isEqualToDictionary:mediaSnapshot],
          "project.media_optional_error_pointer");
    check([project setMediaPath:maximumPath forTrack:2 error:&error] && error == nil &&
          [[[[project tracks] objectAtIndex:2] objectForKey:@"mediaPath"] isEqualToString:maximumPath],
          "project.media_path_byte_limit_inclusive");
    check([project setMediaPath:nil forTrack:2 error:&error] && error == nil &&
          [[[project propertyListRepresentation] objectForKey:@"version"] integerValue] == 1 &&
          [[[project tracks] objectAtIndex:2] objectForKey:@"mediaPath"] == nil &&
          [[[[mediaSnapshot objectForKey:@"tracks"] objectAtIndex:2] objectForKey:@"mediaPath"] isEqualToString:missingPath],
          "project.clearing_last_media_returns_version_one_preserving_snapshots");

    NSDictionary *versionTwo = root_changed(versionOne, @"version", @2);
    reject_document(track_changed(versionOne, @"mediaPath", missingPath), url, MXStudioProjectInvalidDocument,
                    "project.version_one_rejects_media_field");
    for (id path in invalid)
        reject_document(track_changed(versionTwo, @"mediaPath", path), url, MXStudioProjectInvalidDocument,
                        "project.version_two_rejects_invalid_media_path");
    reject_document(track_changed(versionTwo, @"extra", @"unknown"), url, MXStudioProjectInvalidDocument,
                    "project.version_two_rejects_unknown_track_field");
    reject_document(track_changed(track_changed(versionTwo, @"mediaPath", missingPath), @"extra", @"unknown"), url, MXStudioProjectInvalidDocument,
                    "project.version_two_rejects_extra_field_with_media");
    reject_document(root_changed(versionTwo, @"version", @2.0), url, MXStudioProjectInvalidDocument,
                    "project.version_two_rejects_real_version");
    binary = [NSPropertyListSerialization dataWithPropertyList:versionTwo
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    written = binary && [binary writeToURL:url options:NSDataWritingAtomic error:&error];
    check(written, "project.version_two_without_media_fixture_written");
    read = written ? [MXStudioProject readFromURL:url error:&error] : nil;
    check(read && error == nil && [[read propertyListRepresentation] isEqualToDictionary:versionOne],
          "project.version_two_without_media_normalizes_to_version_one");
    NSString *escapedPath=[@"/" stringByPaddingToLength:4096 withString:@"&" startingAtIndex:0];
    NSDictionary *escapedTrack=[[[track_changed(versionTwo,@"mediaPath",escapedPath) objectForKey:@"tracks"] objectAtIndex:0] copy];
    NSMutableArray *many=[NSMutableArray arrayWithCapacity:64];
    for (NSUInteger i=0;i<64;++i) [many addObject:escapedTrack];
    [escapedTrack release];
    NSDictionary *compactDocument=root_changed(versionTwo,@"tracks",many);
    binary=[NSPropertyListSerialization dataWithPropertyList:compactDocument
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    written=binary && [binary length]<=1024*1024 && [binary writeToURL:url options:NSDataWritingAtomic error:&error];
    check(written,"project.compact_binary_escaped_path_fixture_written");
    MXStudioProject *large=written ? [MXStudioProject readFromURL:url error:&error] : nil;
    check(large!=nil && error==nil && [[large tracks] count]==64,"project.valid_binary_with_large_xml_expansion");
    NSURL *destination=[directory URLByAppendingPathComponent:@"preserved-destination.mxstudio"];
    NSData *marker=[@"original destination bytes" dataUsingEncoding:NSUTF8StringEncoding];
    BOOL seeded=[marker writeToURL:destination options:NSDataWritingAtomic error:&error];
    check(seeded,"project.existing_destination_seeded");
    if (large && seeded) {
        check(![large writeToURL:destination error:&error] && model_error(error,MXStudioProjectFileTooLarge) &&
              [[NSData dataWithContentsOfURL:destination] isEqualToData:marker],
              "project.oversize_serialized_xml_rejected_before_destination_change");
        check(![large writeToURL:destination error:NULL] &&
              [[NSData dataWithContentsOfURL:destination] isEqualToData:marker],
              "project.oversize_write_optional_error_preserves_destination");
    }
    [mediaSnapshot release];
    [versionOne release];
}

static void malformed_files(MXStudioProject *project, NSURL *directory)
{
    NSURL *url = [directory URLByAppendingPathComponent:@"broken.mxstudio"];
    NSData *malformed = [@"<?xml version=\"1.0\"?><plist><dict><key>unfinished" dataUsingEncoding:NSUTF8StringEncoding];
    NSError *nativeError = nil, *error = nil;
    id nativeResult = [NSPropertyListSerialization propertyListWithData:malformed options:NSPropertyListImmutable format:NULL error:&nativeError];
    check([malformed writeToURL:url options:NSDataWritingAtomic error:&error], "project.malformed_fixture_written");
    check(nativeResult == nil && [MXStudioProject readFromURL:url error:&error] == nil && same_error(error, nativeError),
          "project.preserves_native_parser_error");
    NSData *binary = [NSPropertyListSerialization dataWithPropertyList:[project propertyListRepresentation]
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
    check(binary && [binary length] > 32, "project.binary_fixture_created");
    if (binary && [binary length] > 32) {
        NSData *truncated = [binary subdataWithRange:NSMakeRange(0, [binary length] / 2)];
        check([truncated writeToURL:url options:NSDataWritingAtomic error:&error], "project.truncated_fixture_written");
        check([MXStudioProject readFromURL:url error:&error] == nil && error != nil, "project.rejects_truncated_binary");
    }
    check([[NSData data] writeToURL:url options:NSDataWritingAtomic error:&error], "project.empty_fixture_written");
    check([MXStudioProject readFromURL:url error:&error] == nil && error != nil, "project.rejects_empty_file");
    NSData *large = [NSMutableData dataWithLength:1024 * 1024 + 1];
    check([large writeToURL:url options:NSDataWritingAtomic error:&error], "project.large_fixture_written");
    check([MXStudioProject readFromURL:url error:&error] == nil && model_error(error, MXStudioProjectFileTooLarge),
          "project.rejects_file_beyond_byte_limit");
    NSURL *absent = [directory URLByAppendingPathComponent:@"never-created.mxstudio"];
    nativeError = nil;
    NSDictionary *attributes = [[NSFileManager defaultManager] attributesOfItemAtPath:[absent path] error:&nativeError];
    check(attributes == nil && [MXStudioProject readFromURL:absent error:&error] == nil && same_error(error, nativeError),
          "project.preserves_native_file_attribute_error");
    check([MXStudioProject readFromURL:directory error:&error] == nil && model_error(error, MXStudioProjectNotRegularFile),
          "project.rejects_directory_before_stream_open");
    NSURL *fifo = [directory URLByAppendingPathComponent:@"not-a-project.fifo"];
    BOOL fifoCreated = mkfifo([[fifo path] fileSystemRepresentation], 0600) == 0;
    check(fifoCreated, "project.named_fifo_fixture_created");
    if (fifoCreated)
        check([MXStudioProject readFromURL:fifo error:&error] == nil && model_error(error, MXStudioProjectNotRegularFile),
              "project.rejects_fifo_without_opening_it");
}

static void imported_boundaries(MXStudioProject *project, NSURL *directory)
{
    NSDictionary *base = [project propertyListRepresentation];
    NSDictionary *track = [NSDictionary dictionaryWithObjectsAndKeys:
        @"Rhythm \u03b1 \U0001f3b5", @"name", [NSNumber numberWithDouble:1], @"frequency",
        [NSNumber numberWithDouble:0], @"gain", [NSNumber numberWithDouble:-1], @"pan",
        [NSNumber numberWithBool:YES], @"mute", nil];
    NSMutableDictionary *document = [[base mutableCopy] autorelease];
    [document setObject:[NSArray arrayWithObject:track] forKey:@"tracks"];
    [document setObject:[NSNumber numberWithDouble:0.01] forKey:@"duration"];
    [document setObject:[NSNumber numberWithDouble:8000] forKey:@"sampleRate"];
    NSURL *url = [directory URLByAppendingPathComponent:@"boundaries.mxstudio"];
    for (NSUInteger boundary = 0; boundary < 2; ++boundary) {
        NSError *error = nil;
        NSData *bytes = [NSPropertyListSerialization dataWithPropertyList:document
            format:NSPropertyListBinaryFormat_v1_0 options:0 error:&error];
        BOOL written = bytes && [bytes writeToURL:url options:NSDataWritingAtomic error:&error];
        check(written, "project.binary_boundary_fixture_written");
        if (written) {
            MXStudioProject *read = [MXStudioProject readFromURL:url error:&error];
            check(read && error == nil && [[read propertyListRepresentation] isEqualToDictionary:document],
                  "project.valid_schema_boundaries_and_unicode_name");
            BOOL saved = read && [read writeToURL:url error:&error];
            check(saved, "project.imported_binary_can_be_saved_as_xml");
            if (saved) {
                MXStudioProject *again = [MXStudioProject readFromURL:url error:&error];
                check(again && [[again propertyListRepresentation] isEqualToDictionary:document], "project.imported_roundtrip_equivalence");
            }
        }
        NSMutableArray *tracks = [NSMutableArray arrayWithCapacity:64];
        NSDictionary *maximumTrack = [NSDictionary dictionaryWithObjectsAndKeys:
            @"Upper boundary", @"name", [NSNumber numberWithDouble:20000], @"frequency",
            [NSNumber numberWithDouble:2], @"gain", [NSNumber numberWithDouble:1], @"pan",
            [NSNumber numberWithBool:NO], @"mute", nil];
        for (NSUInteger index = 0; index < 64; ++index)
            [tracks addObject:maximumTrack];
        [document setObject:tracks forKey:@"tracks"];
        [document setObject:[NSNumber numberWithDouble:600] forKey:@"duration"];
        [document setObject:[NSNumber numberWithDouble:192000] forKey:@"sampleRate"];
    }
}

int main(void)
{
    if (setvbuf(stdout, NULL, _IONBF, 0) != 0) {
        fputs("FAIL studio-project stdout_configuration\n", stderr);
        return 1;
    }
    if (signal(SIGALRM, watchdog) == SIG_ERR) {
        puts("FAIL studio-project watchdog_installation");
        return 1;
    }
    alarm(30);
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    NSURL *directory = nil;
    char *fixturePath = NULL;
    @try {
        NSString *pattern = [NSTemporaryDirectory() stringByAppendingPathComponent:@"maclinx-studio-project-XXXXXX"];
        fixturePath = strdup([pattern fileSystemRepresentation]);
        BOOL created = fixturePath && mkdtemp(fixturePath) != NULL;
        check(created, "project.private_fixture_directory");
        if (created) {
            directory = [[NSURL fileURLWithPath:[NSString stringWithUTF8String:fixturePath] isDirectory:YES] retain];
            printf("PROJECT_FIXTURE_DIR %s\n", fixturePath);
            MXStudioProject *project = [[MXStudioProject alloc] init];
            check(project != nil, "project.initialization");
            if (project) {
                defaults_and_updates(project);
                serialization(project, directory);
                schema_rejections(project, directory);
                media_references(directory);
                malformed_files(project, directory);
                imported_boundaries(project, directory);
                [project release];
            }
        }
    } @catch (NSException *exception) {
        check(NO, "project.unexpected_exception");
        const char *name = [[exception name] UTF8String];
        printf("EXCEPTION_NAME %s\n", name ? name : "unknown");
    } @finally {
        if (directory) {
            NSError *error = nil;
            check([[NSFileManager defaultManager] removeItemAtURL:directory error:&error], "project.private_fixture_cleanup");
            [directory release];
        }
        free(fixturePath);
    }
    [pool drain];
    alarm(0);
    printf("%s studio-project assertions=%u failures=%u\n", failures ? "FAIL" : "PASS", assertions, failures);
    return failures ? 1 : 0;
}
