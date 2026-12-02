/* SPDX-License-Identifier: GPL-3.0-or-later
 * Original public-API contracts for the Maclinx guest.
 * References, scope and execution requirements: CF_CONTRACTS.md.
 * This source does not implement or replace any Core Foundation API.
 */
#include <CoreFoundation/CFArray.h>
#include <CoreFoundation/CFCalendar.h>
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFDate.h>
#include <CoreFoundation/CFDictionary.h>
#include <CoreFoundation/CFError.h>
#include <CoreFoundation/CFLocale.h>
#include <CoreFoundation/CFNumber.h>
#include <CoreFoundation/CFPropertyList.h>
#include <CoreFoundation/CFString.h>
#include <CoreFoundation/CFTimeZone.h>

#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned checks;

static void expect(int condition, const char *name)
{
    ++checks;
    if (!condition) {
        printf("{\"schema_version\":1,\"probe\":\"corefoundation_contracts\","
               "\"status\":\"FAIL\",\"check\":\"%s\",\"checks\":%u}\n", name, checks);
        exit(1);
    }
}

static void watchdog(int signal_number)
{
    (void)signal_number;
    static const char message[] = "{\"schema_version\":1,\"probe\":\"corefoundation_contracts\","
        "\"status\":\"FAIL\",\"check\":\"watchdog_timeout\"}\n";
    (void)write(STDOUT_FILENO, message, sizeof(message) - 1);
    _exit(124);
}

struct item {
    unsigned value;
    unsigned retains;
    unsigned releases;
};

/* These callbacks receive only our mutable items. Their storage outlives every
 * owning collection; counters observe callbacks without inspecting CF internals.
 */
static const void *retain_item(CFAllocatorRef allocator, const void *value)
{
    (void)allocator;
    struct item *item = (struct item *)value;
    ++item->retains;
    return value;
}

static void release_item(CFAllocatorRef allocator, const void *value)
{
    (void)allocator;
    struct item *item = (struct item *)value;
    expect(item->retains > item->releases, "callbacks.release_has_matching_retain");
    ++item->releases;
}

static Boolean equal_item(const void *left, const void *right)
{
    return ((const struct item *)left)->value == ((const struct item *)right)->value;
}

static CFHashCode hash_item(const void *value)
{
    /* Distinct keys deliberately collide; equal keys still have equal hashes. */
    return ((const struct item *)value)->value % 2;
}

static int owned_once(const struct item *item)
{
    return item->retains == item->releases + 1;
}

static int balanced(const struct item *item)
{
    return item->retains == item->releases;
}

static void array_callbacks(void)
{
    struct item first = {.value = 11}, second = {.value = 13};
    struct item replacement = {.value = 17}, equal_first = {.value = 11};
    CFArrayCallBacks callbacks = {0, retain_item, release_item, NULL, equal_item};
    CFMutableArrayRef array = CFArrayCreateMutable(kCFAllocatorDefault, 0, &callbacks);
    expect(array != NULL, "array.create");
    /* Creation copies the callbacks structure, not the caller's pointer. */
    callbacks.retain = NULL;
    callbacks.release = NULL;
    callbacks.equal = NULL;
    CFArrayAppendValue(array, &first);
    CFArrayAppendValue(array, &second);
    expect(CFArrayGetCount(array) == 2, "array.append_count");
    expect(owned_once(&first) && owned_once(&second), "array.owns_inserted_values");
    expect(CFArrayGetValueAtIndex(array, 0) == &first, "array.get_identity");
    expect(CFArrayContainsValue(array, CFRangeMake(0, 2), &equal_first),
           "array.custom_value_equality");
    expect(balanced(&equal_first), "array.lookup_does_not_take_ownership");
    CFArraySetValueAtIndex(array, 0, &replacement);
    expect(balanced(&first) && owned_once(&replacement), "array.replace_ownership");
    CFArrayRemoveValueAtIndex(array, 1);
    expect(CFArrayGetCount(array) == 1 && balanced(&second), "array.remove_ownership");
    CFRelease(array);
    expect(balanced(&replacement), "array.destroy_releases_remaining_value");
}

static void dictionary_callbacks(void)
{
    struct item key = {.value = 3}, collision = {.value = 5}, lookup = {.value = 3};
    struct item value = {.value = 31}, other = {.value = 51};
    struct item replacement = {.value = 71}, ignored = {.value = 91};
    CFDictionaryKeyCallBacks keys = {0, retain_item, release_item, NULL, equal_item, hash_item};
    CFDictionaryValueCallBacks values = {0, retain_item, release_item, NULL, equal_item};
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
                                                                  &keys, &values);
    expect(dictionary != NULL, "dictionary.create");
    keys.retain = NULL;
    keys.release = NULL;
    keys.equal = NULL;
    keys.hash = NULL;
    values.retain = NULL;
    values.release = NULL;
    CFDictionaryAddValue(dictionary, &key, &value);
    CFDictionaryAddValue(dictionary, &collision, &other);
    expect(CFDictionaryGetCount(dictionary) == 2, "dictionary.collision_preserves_keys");
    expect(owned_once(&key) && owned_once(&collision) && owned_once(&value) && owned_once(&other),
           "dictionary.owns_keys_and_values");
    expect(CFDictionaryGetValue(dictionary, &lookup) == &value, "dictionary.custom_key_equality");
    expect(CFDictionaryGetValue(dictionary, &collision) == &other, "dictionary.collision_lookup");
    CFDictionaryAddValue(dictionary, &lookup, &ignored);
    expect(CFDictionaryGetCount(dictionary) == 2 &&
           CFDictionaryGetValue(dictionary, &key) == &value && balanced(&ignored),
           "dictionary.add_existing_key_preserves_value");
    CFDictionaryReplaceValue(dictionary, &lookup, &replacement);
    expect(balanced(&value) && owned_once(&replacement), "dictionary.replace_value_ownership");
    expect(CFDictionaryGetValue(dictionary, &key) == &replacement, "dictionary.replace_value_visible");
    expect(balanced(&lookup), "dictionary.lookup_key_is_not_adopted");
    CFDictionaryRemoveValue(dictionary, &collision);
    expect(balanced(&collision) && balanced(&other), "dictionary.remove_releases_pair");
    CFRelease(dictionary);
    expect(balanced(&key) && balanced(&replacement), "dictionary.destroy_releases_pair");
}

static void cf_object_ownership(void)
{
    char input[] = "retained-value";
    CFStringRef owned = CFStringCreateWithCString(kCFAllocatorDefault, input, kCFStringEncodingUTF8);
    CFMutableArrayRef array = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
    expect(owned != NULL && array != NULL, "ownership.create_objects");
    input[0] = 'X';
    expect(CFEqual(owned, CFSTR("retained-value")), "ownership.string_copies_input");
    CFArrayAppendValue(array, owned);
    CFRelease(owned);
    CFStringRef borrowed = (CFStringRef)CFArrayGetValueAtIndex(array, 0);
    expect(borrowed != NULL && CFEqual(borrowed, CFSTR("retained-value")),
           "ownership.collection_keeps_value_alive");
    CFStringRef retained = (CFStringRef)CFRetain(borrowed);
    expect(retained == borrowed, "ownership.retain_preserves_identity");
    CFArrayRemoveAllValues(array);
    CFRelease(array);
    expect(CFEqual(retained, CFSTR("retained-value")), "ownership.retained_get_survives_collection");
    CFRelease(retained);

    CFMutableStringRef key = CFStringCreateMutableCopy(kCFAllocatorDefault, 0, CFSTR("stable-key"));
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFCopyStringDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    expect(key != NULL && dictionary != NULL, "ownership.copy_key_objects");
    CFDictionarySetValue(dictionary, key, CFSTR("stored-value"));
    CFStringAppend(key, CFSTR("-changed"));
    expect(CFDictionaryContainsKey(dictionary, CFSTR("stable-key")), "ownership.dictionary_copies_string_key");
    expect(!CFDictionaryContainsKey(dictionary, key), "ownership.key_mutation_does_not_change_dictionary");
    CFRelease(key);
    CFRelease(dictionary);
}

/* Original vector: U+0041, U+00E9, U+1F642, U+0000, U+005A.
 * Explicit lengths make the embedded NUL data, not a C-string terminator.
 */
static const UInt8 utf8[] = {0x41, 0xC3, 0xA9, 0xF0, 0x9F, 0x99, 0x82, 0x00, 0x5A};
static const UniChar utf16[] = {0x0041, 0x00E9, 0xD83D, 0xDE42, 0x0000, 0x005A};
static const UInt8 utf16be[] = {0x00, 0x41, 0x00, 0xE9, 0xD8, 0x3D,
                               0xDE, 0x42, 0x00, 0x00, 0x00, 0x5A};

static void string_boundaries(void)
{
    CFStringRef string = CFStringCreateWithBytes(kCFAllocatorDefault, utf8, sizeof(utf8),
                                                kCFStringEncodingUTF8, false);
    CFStringRef from_units = CFStringCreateWithCharacters(kCFAllocatorDefault, utf16, 6);
    CFStringRef from_be = CFStringCreateWithBytes(kCFAllocatorDefault, utf16be, sizeof(utf16be),
                                                 kCFStringEncodingUTF16BE, false);
    expect(string != NULL && from_units != NULL && from_be != NULL, "string.create_encodings");
    expect(CFStringGetLength(string) == 6, "string.length_counts_utf16_units");
    expect(CFEqual(string, from_units) && CFEqual(string, from_be), "string.encoding_equivalence");
    UniChar units[6] = {0};
    CFStringGetCharacters(string, CFRangeMake(0, 6), units);
    expect(memcmp(units, utf16, sizeof(utf16)) == 0, "string.utf16_units_and_embedded_nul");
    expect(CFStringGetCharacterAtIndex(string, 2) == 0xD83D &&
           CFStringGetCharacterAtIndex(string, 3) == 0xDE42, "string.surrogate_pair_indices");

    CFIndex used = -1;
    expect(CFStringGetBytes(string, CFRangeMake(0, 6), kCFStringEncodingUTF8, 0,
                           false, NULL, 0, &used) == 6 && used == (CFIndex)sizeof(utf8),
           "string.utf8_required_size");
    UInt8 output[16];
    memset(output, 0xA5, sizeof(output));
    expect(CFStringGetBytes(string, CFRangeMake(0, 6), kCFStringEncodingUTF8, 0,
                           false, output, sizeof(utf8), &used) == 6 && used == (CFIndex)sizeof(utf8),
           "string.utf8_exact_capacity");
    expect(memcmp(output, utf8, sizeof(utf8)) == 0 && output[sizeof(utf8)] == 0xA5,
           "string.utf8_bytes_and_capacity_guard");
    memset(output, 0xA5, sizeof(output));
    expect(CFStringGetBytes(string, CFRangeMake(0, 6), kCFStringEncodingUTF8, 0,
                           false, output, 6, &used) == 2 && used == 3,
           "string.small_buffer_stops_before_surrogate_pair");
    expect(memcmp(output, utf8, 3) == 0 && output[6] == 0xA5, "string.small_buffer_prefix_and_guard");
    expect(CFStringGetBytes(string, CFRangeMake(2, 2), kCFStringEncodingUTF8, 0,
                           false, output, 4, &used) == 2 && used == 4 &&
           memcmp(output, utf8 + 3, 4) == 0, "string.complete_surrogate_pair_range");
    expect(CFStringGetBytes(string, CFRangeMake(6, 0), kCFStringEncodingUTF8, 0,
                           false, output, sizeof(output), &used) == 0 && used == 0,
           "string.empty_range_at_end");
    expect(CFStringGetBytes(string, CFRangeMake(0, 6), kCFStringEncodingUTF16BE, 0,
                           false, output, sizeof(utf16be), &used) == 6 &&
           used == (CFIndex)sizeof(utf16be) && memcmp(output, utf16be, sizeof(utf16be)) == 0,
           "string.utf16_big_endian_bytes");

    CFStringRef cstring = CFStringCreateWithCharacters(kCFAllocatorDefault, utf16, 4);
    expect(cstring != NULL, "string.create_cstring_vector");
    char cbuffer[8];
    expect(!CFStringGetCString(cstring, cbuffer, 7, kCFStringEncodingUTF8),
           "string.cstring_requires_terminator_space");
    expect(CFStringGetCString(cstring, cbuffer, sizeof(cbuffer), kCFStringEncodingUTF8) &&
           memcmp(cbuffer, utf8, 7) == 0 && cbuffer[7] == '\0', "string.cstring_exact_capacity");
    CFRelease(cstring);

    const UInt8 invalid[][3] = {{0xC0, 0xAF, 0}, {0x80, 0, 0}, {0xE2, 0x82, 0}};
    const CFIndex lengths[] = {2, 1, 2};
    for (unsigned index = 0; index < 3; ++index) {
        CFStringRef rejected = CFStringCreateWithBytes(kCFAllocatorDefault, invalid[index], lengths[index],
                                                      kCFStringEncodingUTF8, false);
        expect(rejected == NULL, "string.rejects_invalid_utf8");
    }
    CFRelease(from_be);
    CFRelease(from_units);
    CFRelease(string);
}

static void data_mutation(void)
{
    UInt8 input[] = {0, 0x7F, 0x80, 0xFF};
    CFDataRef original = CFDataCreate(kCFAllocatorDefault, input, sizeof(input));
    expect(original != NULL, "data.create");
    input[0] = 0x55;
    expect(CFDataGetLength(original) == 4 && CFDataGetBytePtr(original)[0] == 0,
           "data.create_copies_bytes");
    UInt8 range[2] = {0};
    CFDataGetBytes(original, CFRangeMake(1, 2), range);
    expect(range[0] == 0x7F && range[1] == 0x80, "data.range_copy");
    CFMutableDataRef mutable = CFDataCreateMutableCopy(kCFAllocatorDefault, 0, original);
    expect(mutable != NULL, "data.mutable_copy");
    const UInt8 replacement[] = {9, 8, 7};
    CFDataReplaceBytes(mutable, CFRangeMake(1, 2), replacement, sizeof(replacement));
    const UInt8 replaced[] = {0, 9, 8, 7, 0xFF};
    expect(CFDataGetLength(mutable) == 5 && memcmp(CFDataGetBytePtr(mutable), replaced, 5) == 0,
           "data.replace_changes_length");
    CFDataRef snapshot = CFDataCreateCopy(kCFAllocatorDefault, mutable);
    expect(snapshot != NULL, "data.immutable_snapshot");
    const UInt8 appended[] = {0, 42};
    CFDataAppendBytes(mutable, appended, sizeof(appended));
    expect(CFDataGetLength(mutable) == 7 && CFDataGetBytePtr(mutable)[6] == 42, "data.append");
    CFDataDeleteBytes(mutable, CFRangeMake(2, 2));
    const UInt8 deleted[] = {0, 9, 0xFF, 0, 42};
    expect(CFDataGetLength(mutable) == 5 && memcmp(CFDataGetBytePtr(mutable), deleted, 5) == 0,
           "data.delete_shifts_tail");
    CFDataSetLength(mutable, 7);
    expect(CFDataGetLength(mutable) == 7 && CFDataGetBytePtr(mutable)[5] == 0 &&
           CFDataGetBytePtr(mutable)[6] == 0, "data.growth_zero_fills");
    CFDataSetLength(mutable, 3);
    expect(CFDataGetLength(mutable) == 3 && memcmp(CFDataGetBytePtr(mutable), deleted, 3) == 0,
           "data.shrink_keeps_prefix");
    expect(CFDataGetLength(snapshot) == 5 && memcmp(CFDataGetBytePtr(snapshot), replaced, 5) == 0,
           "data.snapshot_is_independent");
    expect(CFDataGetBytePtr(original)[1] == 0x7F, "data.mutable_copy_is_independent");
    CFRelease(snapshot);
    CFRelease(mutable);
    CFRelease(original);
}

static void property_lists(void)
{
    const UInt8 payload[] = {0, 1, 0x80, 0xFF, 42};
    const int integer = -37;
    CFDataRef data = CFDataCreate(kCFAllocatorDefault, payload, sizeof(payload));
    CFNumberRef number = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &integer);
    /* Integer-second date avoids assuming fractional precision in XML output. */
    CFDateRef date = CFDateCreate(kCFAllocatorDefault, 86400);
    CFStringRef title = CFStringCreateWithCharacters(kCFAllocatorDefault, utf16, 4);
    expect(data != NULL && number != NULL && date != NULL && title != NULL, "plist.create_leaves");
    const void *elements[] = {number, kCFBooleanTrue, date};
    CFArrayRef array = CFArrayCreate(kCFAllocatorDefault, elements, 3, &kCFTypeArrayCallBacks);
    expect(array != NULL, "plist.create_nested_array");
    const void *keys[] = {CFSTR("title"), CFSTR("payload"), CFSTR("values")};
    const void *values[] = {title, data, array};
    CFDictionaryRef dictionary = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 3,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    expect(dictionary != NULL, "plist.create_dictionary");
    CFRelease(title);
    CFRelease(data);
    CFRelease(number);
    CFRelease(date);
    CFRelease(array);

    const CFPropertyListFormat formats[] = {kCFPropertyListXMLFormat_v1_0, kCFPropertyListBinaryFormat_v1_0};
    for (unsigned index = 0; index < 2; ++index) {
        expect(CFPropertyListIsValid(dictionary, formats[index]), "plist.valid_for_format");
        CFErrorRef error = NULL;
        CFDataRef encoded = CFPropertyListCreateData(kCFAllocatorDefault, dictionary, formats[index], 0, &error);
        expect(encoded != NULL && CFDataGetLength(encoded) > 0, "plist.serialize");
        if (error != NULL)
            CFRelease(error);
        error = NULL;
        CFPropertyListFormat observed = 0;
        CFPropertyListRef decoded = CFPropertyListCreateWithData(kCFAllocatorDefault, encoded,
            kCFPropertyListImmutable, &observed, &error);
        expect(decoded != NULL && CFGetTypeID(decoded) == CFDictionaryGetTypeID(), "plist.deserialize_dictionary");
        expect(observed == formats[index], "plist.detected_format");
        expect(CFEqual(dictionary, decoded), "plist.roundtrip_value_equality");
        if (error != NULL)
            CFRelease(error);
        CFRelease(decoded);
        CFRelease(encoded);
    }
    CFRelease(dictionary);

    /* Incomplete XML is invalid in every accepted property-list format. */
    const UInt8 malformed[] = "<?xml version=\"1.0\"?><plist><dict><key>unfinished</key>";
    CFDataRef invalid = CFDataCreate(kCFAllocatorDefault, malformed, sizeof(malformed) - 1);
    expect(invalid != NULL, "plist.create_corrupt_input");
    CFErrorRef error = NULL;
    CFPropertyListRef rejected = CFPropertyListCreateWithData(kCFAllocatorDefault, invalid,
        kCFPropertyListImmutable, NULL, &error);
    expect(rejected == NULL, "plist.corrupt_input_returns_null");
    expect(error != NULL && CFGetTypeID(error) == CFErrorGetTypeID(), "plist.corrupt_input_returns_owned_error");
    expect(CFErrorGetCode(error) == kCFPropertyListReadCorruptError, "plist.corrupt_input_error_code");
    CFRelease(error);
    CFRelease(invalid);
}

static void absolute_time(void)
{
    CFDateRef epoch = CFDateCreate(kCFAllocatorDefault, 0);
    CFDateRef fraction = CFDateCreate(kCFAllocatorDefault, 17.5);
    expect(epoch != NULL && fraction != NULL, "time.create_dates");
    expect(CFDateGetAbsoluteTime(epoch) == 0 && CFDateGetAbsoluteTime(fraction) == 17.5,
           "time.date_preserves_absolute_value");
    expect(CFDateGetTimeIntervalSinceDate(fraction, epoch) == 17.5 &&
           CFDateGetTimeIntervalSinceDate(epoch, fraction) == -17.5, "time.signed_date_interval");
    expect(CFDateCompare(epoch, fraction, NULL) == kCFCompareLessThan &&
           CFDateCompare(fraction, epoch, NULL) == kCFCompareGreaterThan &&
           CFDateCompare(epoch, epoch, NULL) == kCFCompareEqualTo, "time.date_comparison");

    CFCalendarRef calendar = CFCalendarCreateWithIdentifier(kCFAllocatorDefault, kCFGregorianCalendar);
    CFTimeZoneRef zone = CFTimeZoneCreateWithTimeIntervalFromGMT(kCFAllocatorDefault, 0);
    expect(calendar != NULL && zone != NULL, "time.create_gregorian_gmt");
    CFCalendarSetTimeZone(calendar, zone);
    CFRelease(zone);
    CFAbsoluteTime composed = 1;
    expect(CFCalendarComposeAbsoluteTime(calendar, &composed, "yMdHms", 2001, 1, 1, 0, 0, 0),
           "time.compose_reference_epoch");
    expect(composed == 0, "time.reference_epoch_is_zero");
    expect(CFCalendarComposeAbsoluteTime(calendar, &composed, "yMdHms", 1970, 1, 1, 0, 0, 0),
           "time.compose_unix_epoch");
    expect(composed + kCFAbsoluteTimeIntervalSince1970 == 0, "time.public_unix_epoch_offset");
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    expect(CFCalendarDecomposeAbsoluteTime(calendar, -1, "yMdHms", &year, &month, &day,
                                          &hour, &minute, &second), "time.decompose_before_epoch");
    expect(year == 2000 && month == 12 && day == 31 && hour == 23 && minute == 59 && second == 59,
           "time.before_epoch_components");
    expect(CFCalendarComposeAbsoluteTime(calendar, &composed, "yMdHms", 2000, 2, 29, 12, 34, 56),
           "time.compose_leap_day");
    expect(CFCalendarDecomposeAbsoluteTime(calendar, composed, "yMdHms", &year, &month, &day,
                                          &hour, &minute, &second), "time.decompose_leap_day");
    expect(year == 2000 && month == 2 && day == 29 && hour == 12 && minute == 34 && second == 56,
           "time.leap_day_roundtrip");
    CFRelease(calendar);
    CFRelease(fraction);
    CFRelease(epoch);
}

int main(void)
{
    expect(signal(SIGALRM, watchdog) != SIG_ERR, "watchdog.install");
    alarm(30);
    array_callbacks();
    dictionary_callbacks();
    cf_object_ownership();
    string_boundaries();
    data_mutation();
    property_lists();
    absolute_time();
    alarm(0);
    printf("{\"schema_version\":1,\"probe\":\"corefoundation_contracts\","
           "\"status\":\"PASS\",\"checks\":%u}\n", checks);
    return 0;
}
