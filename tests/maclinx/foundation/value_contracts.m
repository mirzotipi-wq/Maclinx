/* Original Foundation guest contracts. Public references are in README.md. */
#import <Foundation/NSArray.h>
#import <Foundation/NSAutoreleasePool.h>
#import <Foundation/NSBundle.h>
#import <Foundation/NSData.h>
#import <Foundation/NSDate.h>
#import <Foundation/NSDictionary.h>
#import <Foundation/NSError.h>
#import <Foundation/NSException.h>
#import <Foundation/NSFileManager.h>
#import <Foundation/NSNull.h>
#import <Foundation/NSPropertyList.h>
#import <Foundation/NSString.h>
#import <Foundation/NSURL.h>
#import <Foundation/NSUndoManager.h>
#import <Foundation/NSValue.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if __has_feature(objc_arc)
#error "Compile without ARC: this probe checks explicit collection ownership."
#endif

static unsigned assertions, failures;

static int check(int condition, const char *name)
{
    ++assertions;
    failures += !condition;
    printf("%s %s\n", condition ? "PASS" : "FAIL", name);
    return condition;
}

static void expect_exception(NSString *expected, const char *name, void (^body)(void))
{
    BOOL matched = NO;
    @try { body(); }
    @catch (NSException *exception) { matched = [[exception name] isEqualToString:expected]; }
    @catch (id exception) { (void)exception; }
    check(matched, name);
}

static void run_case(const char *name, void (^body)(void))
{
    @try { body(); }
    @catch (id exception) {
        (void)exception;
        char label[96];
        snprintf(label, sizeof(label), "%s.unexpected_exception", name);
        check(0, label);
    }
}

/* Static storage remains valid even if a broken collection releases late. */
static unsigned arrayDestroyed, dictionaryDestroyed;
@interface MXOwnedValue : NSObject { unsigned *counter; }
- (instancetype)initWithCounter:(unsigned *)value;
@end
@implementation MXOwnedValue
- (instancetype)initWithCounter:(unsigned *)value
{
    self = [super init];
    if (self) counter = value;
    return self;
}
- (void)dealloc { ++*counter; [super dealloc]; }
@end

static void collections(void)
{
    NSMutableArray *owner = [[NSMutableArray alloc] init];
    MXOwnedValue *element = [[MXOwnedValue alloc] initWithCounter:&arrayDestroyed];
    [owner addObject:element];
    [element release];
    check(arrayDestroyed == 0 && [owner count] == 1, "array.retains_element");
    [owner removeAllObjects];
    check(arrayDestroyed == 1, "array.removal_releases_element");
    [owner release];

    NSMutableString *leaf = [NSMutableString stringWithString:@"seed"];
    NSMutableArray *source = [NSMutableArray arrayWithObject:leaf];
    NSArray *snapshot = [source copy];
    NSMutableArray *editable = [source mutableCopy];
    [source addObject:@"source-only"];
    [editable addObject:@"copy-only"];
    [leaf appendString:@"-changed"];
    check([snapshot count] == 1 && [source count] == 2 && [editable count] == 2,
          "array.copy_container_independence");
    check([snapshot objectAtIndex:0] == leaf &&
          [[snapshot objectAtIndex:0] isEqualToString:@"seed-changed"], "array.copy_is_shallow");
    check([[editable objectAtIndex:1] isEqual:@"copy-only"], "array.mutable_copy_accepts_mutation");
    [snapshot release];
    [editable release];
    id invalid = nil;
    expect_exception(NSInvalidArgumentException, "array.nil_element_exception", ^{ [source addObject:invalid]; });
    expect_exception(NSRangeException, "array.index_exception", ^{ (void)[source objectAtIndex:[source count]]; });

    NSMutableDictionary *dictionary = [[NSMutableDictionary alloc] init];
    NSMutableString *key = [NSMutableString stringWithString:@"original-key"];
    MXOwnedValue *value = [[MXOwnedValue alloc] initWithCounter:&dictionaryDestroyed];
    [dictionary setObject:value forKey:key];
    [value release];
    [key appendString:@"-changed"];
    check(dictionaryDestroyed == 0 && [dictionary objectForKey:@"original-key"] != nil,
          "dictionary.retains_value_and_copies_key");
    check([dictionary objectForKey:key] == nil, "dictionary.key_copy_is_independent");
    NSDictionary *saved = [dictionary copy];
    [dictionary removeAllObjects];
    check([saved count] == 1 && dictionaryDestroyed == 0, "dictionary.copy_retains_value");
    [saved release];
    check(dictionaryDestroyed == 1, "dictionary.last_owner_releases_value");
    expect_exception(NSInvalidArgumentException, "dictionary.nil_value_exception",
                     ^{ [dictionary setObject:invalid forKey:@"key"]; });
    expect_exception(NSInvalidArgumentException, "dictionary.nil_key_exception",
                     ^{ [dictionary setObject:@"value" forKey:invalid]; });
    [dictionary release];
}

static void strings(void)
{
    NSString *text = @"A\u00e9\U0001f642e\u0301";
    check([text length] == 6, "string.utf16_length");
    check([text characterAtIndex:2] == 0xd83d && [text characterAtIndex:3] == 0xde42,
          "string.surrogate_pair_units");
    check([text lengthOfBytesUsingEncoding:NSUTF8StringEncoding] == 10, "string.utf8_byte_length");
    NSRange emoji = [text rangeOfComposedCharacterSequenceAtIndex:3];
    NSRange accent = [text rangeOfComposedCharacterSequenceAtIndex:5];
    check(emoji.location == 2 && emoji.length == 2 && accent.location == 4 && accent.length == 2,
          "string.composed_ranges");
    check([[@"e\u0301" precomposedStringWithCanonicalMapping] isEqualToString:@"\u00e9"],
          "string.canonical_composition");
    NSData *encoded = [text dataUsingEncoding:NSUTF8StringEncoding];
    NSString *decoded = [[NSString alloc] initWithData:encoded encoding:NSUTF8StringEncoding];
    check([decoded isEqualToString:text], "string.utf8_roundtrip");
    [decoded release];
    const unsigned char invalidUTF8[] = {0xc3, 0x28};
    NSString *invalid = [[NSString alloc] initWithBytes:invalidUTF8 length:sizeof(invalidUTF8)
                                             encoding:NSUTF8StringEncoding];
    check(invalid == nil, "string.invalid_utf8_rejected");
    [invalid release];
    NSMutableString *mutable = [text mutableCopy];
    NSString *frozen = [mutable copy];
    [mutable replaceCharactersInRange:NSMakeRange(0, 1) withString:@"Z"];
    check([text isEqualToString:frozen] && [mutable characterAtIndex:0] == 'Z' &&
          [frozen characterAtIndex:0] == 'A', "string.copy_mutation_independence");
    NSString *emptySuffix = [text substringWithRange:NSMakeRange([text length], 0)];
    check(emptySuffix != nil && [emptySuffix length] == 0,
          "string.empty_end_range");
    expect_exception(NSRangeException, "string.index_exception",
                     ^{ (void)[text characterAtIndex:[text length]]; });
    [frozen release];
    [mutable release];
}

static BOOL write_data(NSData *data, NSURL *url, const char *name)
{
    NSError *error = nil;
    BOOL success = data != nil && [data writeToURL:url options:NSDataWritingAtomic error:&error];
    check(success, name);
    if (!success && error != nil)
        printf("DETAIL file_error domain=%s code=%ld\n", [[error domain] UTF8String], (long)[error code]);
    return success;
}

static void data_and_files(NSString *root)
{
    unsigned char original[] = {0x00, 0x17, 0x80, 0xff};
    const unsigned char expected[] = {0x00, 0x17, 0x80, 0xff};
    NSData *data = [NSData dataWithBytes:original length:sizeof(original)];
    original[1] = 0x99;
    check([data length] == sizeof(expected) && memcmp([data bytes], expected, sizeof(expected)) == 0,
          "data.copies_source_bytes");
    NSMutableData *editable = [data mutableCopy];
    NSData *snapshot = [editable copy];
    const unsigned char extra = 0x55;
    [editable appendBytes:&extra length:1];
    check([snapshot isEqualToData:data] && [editable length] == [data length] + 1,
          "data.copy_mutation_independence");
    [snapshot release];
    [editable release];
    NSData *empty = [NSData data];
    check(empty != nil && [empty length] == 0, "data.empty_value");

    NSString *path = [root stringByAppendingPathComponent:@"round trip \u00e9.bin"];
    NSURL *url = [NSURL fileURLWithPath:path];
    check([url isFileURL] && [[url path] isEqualToString:path], "url.file_unicode_path");
    check([[url absoluteString] rangeOfString:@"%20"].location != NSNotFound,
          "url.file_space_escaping");
    if (!write_data(data, url, "data.atomic_file_write")) return;
    NSError *error = nil;
    NSData *read = [NSData dataWithContentsOfURL:url options:0 error:&error];
    check([read isEqualToData:data], "data.file_url_roundtrip");
    error = nil;
    NSDictionary *attributes = [[NSFileManager defaultManager] attributesOfItemAtPath:path error:&error];
    check(attributes != nil && [[attributes objectForKey:NSFileSize] unsignedLongLongValue] == [data length],
          "file_manager.written_size");
    NSURL *missing = [NSURL fileURLWithPath:[root stringByAppendingPathComponent:@"absent.bin"]];
    error = nil;
    check([NSData dataWithContentsOfURL:missing options:0 error:&error] == nil && error != nil,
          "data.missing_file_error");
    NSURL *unwritable = [NSURL fileURLWithPath:[root stringByAppendingPathComponent:@"absent-parent/item.bin"]];
    error = nil;
    check(![data writeToURL:unwritable options:NSDataWritingAtomic error:&error] && error != nil,
          "data.missing_parent_write_error");
}

static void property_lists(void)
{
    const unsigned char bytes[] = {0, 1, 2, 255};
    NSDictionary *value = @{@"title": @"\u00e9\U0001f642", @"count": @7, @"enabled": @YES,
        @"items": @[@"first", @"second"], @"bytes": [NSData dataWithBytes:bytes length:sizeof(bytes)],
        @"date": [NSDate dateWithTimeIntervalSince1970:1234567890]};
    const NSPropertyListFormat formats[] = {NSPropertyListXMLFormat_v1_0, NSPropertyListBinaryFormat_v1_0};
    const char *names[] = {"xml", "binary"};
    for (unsigned index = 0; index < 2; ++index) {
        char label[96];
        NSError *error = nil;
        NSData *serialized = [NSPropertyListSerialization dataWithPropertyList:value
            format:formats[index] options:0 error:&error];
        snprintf(label, sizeof(label), "plist.%s.serialize", names[index]);
        if (!check(serialized != nil, label)) continue;
        NSPropertyListFormat detected = 0;
        error = nil;
        id restored = [NSPropertyListSerialization propertyListWithData:serialized
            options:NSPropertyListImmutable format:&detected error:&error];
        snprintf(label, sizeof(label), "plist.%s.roundtrip_and_format", names[index]);
        check([restored isEqual:value] && detected == formats[index], label);
        error = nil;
        NSMutableDictionary *mutable = [NSPropertyListSerialization propertyListWithData:serialized
            options:NSPropertyListMutableContainersAndLeaves format:NULL error:&error];
        if (!check(mutable != nil, "plist.mutable_parse")) continue;
        [(NSMutableString *)[mutable objectForKey:@"title"] appendString:@"!"];
        [(NSMutableArray *)[mutable objectForKey:@"items"] addObject:@"third"];
        [mutable setObject:@1 forKey:@"added"];
        snprintf(label, sizeof(label), "plist.%s.mutable_containers_and_leaves", names[index]);
        check([[mutable objectForKey:@"items"] count] == 3 &&
              [[mutable objectForKey:@"title"] hasSuffix:@"!"] && [value objectForKey:@"added"] == nil, label);
    }
    check(![NSPropertyListSerialization propertyList:@{ @"invalid": [NSNull null] }
                                    isValidForFormat:NSPropertyListBinaryFormat_v1_0],
          "plist.unsupported_value_validation");
    NSData *corrupt = [@"<?xml version=\"1.0\"?><plist><array><string>unterminated"
        dataUsingEncoding:NSUTF8StringEncoding];
    NSError *error = nil;
    check([NSPropertyListSerialization propertyListWithData:corrupt options:0 format:NULL error:&error] == nil
          && error != nil, "plist.corrupt_input_error");
}

static void bundle_metadata(NSString *root)
{
    NSString *path = [root stringByAppendingPathComponent:@"MXValues.bundle"];
    NSString *resources = [path stringByAppendingPathComponent:@"Contents/Resources"];
    NSString *macos = [path stringByAppendingPathComponent:@"Contents/MacOS"];
    NSFileManager *manager = [NSFileManager defaultManager];
    NSError *error = nil;
    if (!check([manager createDirectoryAtPath:resources withIntermediateDirectories:YES attributes:nil error:&error],
               "bundle.create_resources_directory")) return;
    error = nil;
    if (!check([manager createDirectoryAtPath:macos withIntermediateDirectories:YES attributes:nil error:&error],
               "bundle.create_executable_directory")) return;
    NSString *xml = @"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<plist version=\"1.0\"><dict>"
        "<key>CFBundleIdentifier</key><string>org.maclinx.synthetic.FoundationValues</string>"
        "<key>CFBundleExecutable</key><string>MXMetadataOnly</string>"
        "<key>CFBundleName</key><string>MXValues</string>"
        "<key>CFBundlePackageType</key><string>BNDL</string>"
        "<key>CFBundleVersion</key><string>1</string>"
        "</dict></plist>";
    NSURL *info = [NSURL fileURLWithPath:[path stringByAppendingPathComponent:@"Contents/Info.plist"]];
    NSURL *resource = [NSURL fileURLWithPath:[resources stringByAppendingPathComponent:@"fixture.txt"]];
    NSURL *executable = [NSURL fileURLWithPath:[macos stringByAppendingPathComponent:@"MXMetadataOnly"]];
    NSData *payload = [@"original resource \u00e9\n" dataUsingEncoding:NSUTF8StringEncoding];
    if (!write_data([xml dataUsingEncoding:NSUTF8StringEncoding], info, "bundle.write_info") ||
        !write_data(payload, resource, "bundle.write_resource") ||
        !write_data([@"Metadata-only placeholder; never execute or load.\n" dataUsingEncoding:NSUTF8StringEncoding],
                    executable, "bundle.write_executable_placeholder")) return;
    error = nil;
    if (!check([manager setAttributes:@{NSFilePosixPermissions: @0755} ofItemAtPath:[executable path] error:&error],
               "bundle.set_fixture_permissions")) return;
    NSBundle *bundle = [NSBundle bundleWithPath:path];
    if (!check(bundle != nil, "bundle.metadata_initialization")) return;
    check([[bundle bundleIdentifier] isEqualToString:@"org.maclinx.synthetic.FoundationValues"] &&
          [[bundle objectForInfoDictionaryKey:@"CFBundleName"] isEqualToString:@"MXValues"],
          "bundle.info_dictionary_metadata");
    check([[[bundle resourceURL] path] isEqualToString:resources], "bundle.resource_directory");
    check([[[bundle executableURL] path] isEqualToString:[executable path]], "bundle.executable_metadata_url");
    NSURL *found = [bundle URLForResource:@"fixture" withExtension:@"txt"];
    check(found != nil && [[NSData dataWithContentsOfURL:found] isEqualToData:payload], "bundle.resource_lookup");
    check([bundle URLForResource:@"absent" withExtension:@"txt"] == nil, "bundle.missing_resource");
}

/* This fixture is a value model using NSUndoManager, not an NSDocument substitute. */
@interface MXValueDocument : NSObject {
    NSUndoManager *manager;
    NSString *text;
    NSString *savedText;
}
- (NSUndoManager *)undoManager;
- (NSString *)text;
- (void)setText:(NSString *)value;
- (void)markSaved;
- (BOOL)isDirty;
@end
@implementation MXValueDocument
- (instancetype)init
{
    self = [super init];
    if (self) {
        manager = [[NSUndoManager alloc] init];
        [manager setGroupsByEvent:NO];
        text = [@"base" copy];
        savedText = [text copy];
    }
    return self;
}
- (void)dealloc
{
    [manager removeAllActionsWithTarget:self];
    [manager release]; [text release]; [savedText release]; [super dealloc];
}
- (NSUndoManager *)undoManager { return manager; }
- (NSString *)text { return text; }
- (void)setText:(NSString *)value
{
    [manager registerUndoWithTarget:self selector:@selector(setText:) object:text];
    NSString *replacement = [value copy];
    [text release]; text = replacement;
}
- (void)markSaved { [savedText release]; savedText = [text copy]; }
- (BOOL)isDirty { return ![text isEqualToString:savedText]; }
@end

static void edit(MXValueDocument *document, NSString *value)
{
    NSUndoManager *manager = [document undoManager];
    [manager beginUndoGrouping];
    [document setText:value];
    [manager endUndoGrouping];
}

static void undo_document(void)
{
    MXValueDocument *document = [[MXValueDocument alloc] init];
    NSUndoManager *manager = [document undoManager];
    check(![document isDirty] && ![manager canUndo] && ![manager canRedo], "undo.initial_document_state");
    edit(document, @"first");
    check([document isDirty] && [manager canUndo], "undo.edit_changes_state");
    [manager undo];
    check([[document text] isEqualToString:@"base"] && ![document isDirty] && [manager canRedo],
          "undo.restores_saved_state");
    [manager redo];
    check([[document text] isEqualToString:@"first"] && [document isDirty], "undo.redo_reapplies_state");
    [document markSaved];
    check(![document isDirty], "undo.mark_saved_state");
    edit(document, @"second");
    [manager undo];
    check([manager canUndo] && [manager canRedo], "undo.history_before_unlimited_limit");
    [manager setLevelsOfUndo:0];
    check([manager canUndo] && [manager canRedo], "undo.zero_limit_preserves_existing_history");
    if ([manager canRedo]) [manager redo];
    check([[document text] isEqualToString:@"second"], "undo.redo_after_unlimited_limit");
    if ([manager canUndo]) [manager undo];
    edit(document, @"branch");
    check(![manager canRedo] && [[document text] isEqualToString:@"branch"], "undo.new_edit_clears_redo");
    [manager removeAllActions];
    check(![manager canUndo] && ![manager canRedo], "undo.remove_all_actions");
    [manager disableUndoRegistration];
    [manager disableUndoRegistration];
    [document setText:@"untracked"];
    [manager enableUndoRegistration];
    check(![manager isUndoRegistrationEnabled] && ![manager canUndo], "undo.nested_disable");
    [manager enableUndoRegistration];
    check([manager isUndoRegistrationEnabled], "undo.balanced_enable");
    expect_exception(NSInternalInconsistencyException, "undo.unbalanced_enable_exception",
                     ^{ [manager enableUndoRegistration]; });
    expect_exception(NSInternalInconsistencyException, "undo.unbalanced_group_exception",
                     ^{ [manager endUndoGrouping]; });
    [document release];
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    char temporary[] = "/tmp/maclinx-foundation-XXXXXX";
    char *created = mkdtemp(temporary);
    if (!check(created != NULL, "fixture.unique_directory")) {
        printf("DETAIL fixture_errno=%d\n", errno);
        [pool drain];
        return EXIT_FAILURE;
    }
    printf("FIXTURE_ROOT %s\n", created);
    NSString *root = [[NSString stringWithUTF8String:created] stringByResolvingSymlinksInPath];
    run_case("collections", ^{ collections(); });
    run_case("strings", ^{ strings(); });
    run_case("data_files", ^{ data_and_files(root); });
    run_case("property_lists", ^{ property_lists(); });
    run_case("bundle", ^{ bundle_metadata(root); });
    run_case("undo", ^{ undo_document(); });
    /* Preserve only this unique fixture for host cleanup after guest shutdown. */
    [pool drain];
    printf("%s foundation-values assertions=%u failures=%u\n",
           failures == 0 ? "PASS" : "FAIL", assertions, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
