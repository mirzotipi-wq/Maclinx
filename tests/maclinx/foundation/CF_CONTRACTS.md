# Core Foundation public contracts

`cf_contracts.c` is an original, standalone guest test. It calls the existing
Core Foundation APIs through their public headers; it does not implement a
replacement collection, Unicode converter, property-list parser or calendar.
The source uses synthetic values and in-memory data only.

## Contracts covered

| Area | Observable requirements |
|---|---|
| Custom array callbacks | Creation copies the callback structure; inserted values gain collection ownership; equal-but-distinct values use the equality callback; replacement, removal and destruction balance ownership. |
| Custom dictionary callbacks | Both keys and values gain ownership; distinct keys with the same hash remain distinct; equal lookup keys work; adding an existing key preserves its value; replacing/removing values releases the appropriate ownership. |
| CF object ownership | Creating a string copies its input; CFType array callbacks preserve an inserted object after its creator releases it; retaining a borrowed Get result keeps it alive after the collection is released. |
| Copied dictionary keys | `kCFCopyStringDictionaryKeyCallBacks` isolates stored keys from later mutation of the caller's mutable string. |
| UTF-8 and UTF-16 | The original vector `U+0041 U+00E9 U+1F642 U+0000 U+005A` occupies six UTF-16 units and nine UTF-8 bytes. UTF-16BE and native-unit creation agree; explicit lengths preserve the interior NUL; complete surrogate-pair ranges convert correctly. |
| Buffer boundaries | Required byte counts, exact-capacity buffers, a buffer too short for the next complete scalar, an empty range at the string end, and C-string terminator space are checked. Sentinels check the supplied UTF-8 capacity. |
| Malformed UTF-8 | Independently constructed overlong, isolated-continuation and truncated sequences must not become valid strings. |
| CFData | Input bytes are copied; range extraction, size-changing replacement, append, deletion, zero-filled growth and truncation preserve the documented bytes; mutable copies and immutable snapshots remain independent. |
| Property lists | A nested dictionary containing Unicode text, binary data, a number, a Boolean and a date survives XML and binary serialization. Parsed format and structural equality are checked. Incomplete XML yields an owned CFError with the documented corrupt-input code. |
| Dates and calendars | CFDate preserves an exact fractional absolute value and signed intervals. An explicitly Gregorian calendar in GMT composes the 2001 reference epoch and 1970 Unix epoch, decomposes a negative absolute time, and round-trips a leap-day date. |

The callback counters belong to the test's own objects. The test does not use
`CFGetRetainCount`, inspect collection internals, or require a particular number
of hash/equality callback invocations. Every callback value remains alive until
its collection is destroyed. Comparisons observe balanced ownership at public
operation boundaries.

All ranges and lengths passed to CF APIs are valid. Negative cases exercise
documented conversion/parsing failure or inadequate output capacity; they do not
rely on undefined behavior from out-of-bounds indices or invalid object types.

## Build and run

The campaign's staged runner registers the probe as `corefoundation` and links
against `CoreFoundation` when a real guest installation is available.

```sh
python3 tools/compatibility/guest.py --probe corefoundation --build-dir /tmp/maclinx-cf
python3 tools/compatibility/guest.py --probe corefoundation --build-dir /tmp/maclinx-cf --link
```

The first command compiles an x86_64 Mach-O object using the repository's source
SDK. It does not establish that the framework links. The second additionally
requires an installed guest `libSystem.B.dylib` and framework libraries; missing
prerequisites must remain a blocked result.

Only after a guest installation is ready and its owner has coordinated testing,
use the staged runner's explicit execution option:

```sh
python3 tools/compatibility/guest.py --probe corefoundation --build-dir /tmp/maclinx-cf --run
```

The runner signs and launches the original probe through the existing guest,
closes stdin, captures output and applies its external timeout. The probe also
installs a 30-second watchdog. It exits at the first failed contract with a JSON
record naming that check. It emits a final JSON record with
`"probe":"corefoundation_contracts","status":"PASS"` and a `checks` count only
after all checks execute successfully. A compiler success or a symbol listing
must never be used as that runtime result.

## Recorded Wave 04 evidence

Using Debian Clang/LLVM 19.1.7, the source compiled with
`-target x86_64-apple-macos10.15`, the repository source SDK,
`-D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -fblocks -Wall -Wextra -Werror -std=gnu11`.
No header substitutions, guessed declarations or warning suppressions were
needed. LLVM and the campaign parser identify the 24,448-byte output as a
64-bit x86_64 `MH_OBJECT`. Its unresolved references are metadata, not evidence
that the linked APIs exist or behave correctly.

The staged runner recorded a passing compile stage followed by a blocked link
prerequisite: its default guest root `/usr/local/libexec/darling` was absent,
so guest `/usr/lib/libSystem.B.dylib` could not resolve. The runner exited 2,
reported `guest_execution: not_performed`, and kept `behavior_validated: false`.
No guest checks have executed, and no API defect is established by this wave.

## Design limits

- Property-list tests compare values and detected formats, not serialized byte
  ordering, whitespace, exact number widths, or fractional XML date precision.
- Calendar cases use explicit GMT and modern Gregorian dates. They make no
  claims about current-clock accuracy, leap seconds, daylight-saving behavior,
  historical calendars or locale-specific formatting. Deprecated Gregorian
  convenience functions are not needed.
- Unicode checks do not claim complete normalization, grapheme segmentation or
  exhaustive encoding coverage. They do not test isolated UTF-16 surrogates,
  whose conversion policy would require separate contract evidence.
- This C probe does not establish toll-free bridging or Objective-C ownership
  across Foundation. Separate Foundation probes cover their own public APIs.
- The test has no application identifiers, external files, network operations,
  hardware assumptions, private API declarations or replacement runtime stubs.

## Public references and provenance

All test code and byte sequences were written independently for this campaign.
The contracts come from public documentation, public header declarations and
the UTF-8 standard. No external tests, implementation code, Apple system
binaries, application files, restricted source or CoreCrypto source were used.

- [Core Foundation ownership policy](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFMemoryMgmt/Concepts/Ownership.html)
- [Collection customization](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFCollections/Articles/custom.html)
- [CFArrayCreateMutable](https://developer.apple.com/documentation/corefoundation/cfarraycreatemutable(_:_:_:))
- [CFDictionaryCreateMutable](https://developer.apple.com/documentation/corefoundation/cfdictionarycreatemutable(_:_:_:_:))
- [CFType array callbacks](https://developer.apple.com/documentation/corefoundation/kcftypearraycallbacks)
- [Copied string dictionary keys](https://developer.apple.com/documentation/corefoundation/kcfcopystringdictionarykeycallbacks)
- [CFStringGetBytes](https://developer.apple.com/documentation/corefoundation/cfstringgetbytes(_:_:_:_:_:_:_:_:))
- [CFStringCreateWithBytes](https://developer.apple.com/documentation/corefoundation/cfstringcreatewithbytes(_:_:_:_:_:))
- [RFC 3629: UTF-8](https://www.rfc-editor.org/rfc/rfc3629)
- [CFDataSetLength](https://developer.apple.com/documentation/corefoundation/cfdatasetlength(_:_:))
- [CFPropertyListCreateData](https://developer.apple.com/documentation/corefoundation/cfpropertylistcreatedata(_:_:_:_:_:))
- [CFPropertyListCreateWithData](https://developer.apple.com/documentation/corefoundation/cfpropertylistcreatewithdata(_:_:_:_:_:))
- [CFCalendar and component types](https://developer.apple.com/documentation/corefoundation/cfcalendar)
- [CFCalendarComposeAbsoluteTime](https://developer.apple.com/documentation/corefoundation/cfcalendarcomposeabsolutetime)
- [CFCalendarDecomposeAbsoluteTime](https://developer.apple.com/documentation/corefoundation/cfcalendardecomposeabsolutetime)
- [CF absolute time](https://developer.apple.com/documentation/corefoundation/cfabsolutetime)

The corresponding public headers are `CFArray.h`, `CFDictionary.h`, `CFString.h`,
`CFData.h`, `CFPropertyList.h`, `CFError.h`, `CFNumber.h`, `CFDate.h`, `CFLocale.h`,
`CFCalendar.h` and `CFTimeZone.h` under the source SDK's
`System/Library/Frameworks/CoreFoundation.framework/Headers`.
