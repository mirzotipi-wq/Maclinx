# Wave 04 — Foundation contracts and real framework links

## 1. Investigation

Work packages 31–40 use Wave 03's working source-SDK compilation path. Reviewed
Foundation and CoreFoundation ownership, values, Unicode, property lists,
resources, notifications, scheduling, undo and documented time conversion.

## 2. Findings

The inherited frameworks already contain substantial implementations. A concrete
source defect exists in the pinned Foundation `NSUndoManager`: assigning an undo
limit of zero trims existing undo/redo arrays to zero. The public contract says
zero means unlimited. A strict original regression records this discrepancy;
it has not yet been reproduced in a running guest.

## 3. Implemented

Three original guest programs exercise value/document contracts, asynchronous
scheduling and CoreFoundation collections/data/time. They use public APIs,
checked errors, explicit ownership and bounded waits. The value probe builds its
own uniquely named bundle and document fixtures; no application data is used.

## 4. Files

`tests/maclinx/foundation/{value_contracts.m,scheduling_contracts.m,cf_contracts.c}`,
their READMEs, and registrations in `tools/compatibility/guest-probes.json`.
The staged builder additionally verifies fresh Mach-O type/architecture, handles
guest-absolute library symlinks and records the post-signing executable hash.

## 5. Public references

Each probe README cites the relevant Apple public collection, string, property
list, NSBundle, NSUndoManager, notification, operation, timer and CF interfaces.
All fixtures and assertions were independently written. No external framework
implementation was copied. The public Darling release below supplies link inputs,
not implementation guidance.

## 6. Decisions

Preserve inherited Foundation. Keep the zero-limit undo assertion strict.
Integrating that dependency fix requires a separately publishable Foundation
commit and a parent gitlink update; no unpublishable local gitlink, generated
source override or suppressed assertion is introduced here. A new linker input
source is explicitly distinguished from the current checkout's validation.

## 7. Commands

```sh
python3 tools/compatibility/guest.py --probe foundation-values --build-dir /tmp/mx-values
python3 tools/compatibility/guest.py --probe foundation-scheduling --build-dir /tmp/mx-scheduling
python3 tools/compatibility/guest.py --probe corefoundation --build-dir /tmp/mx-cf
# With a deliberately selected guest library tree:
python3 tools/compatibility/guest.py --probe foundation-values --build-dir /tmp/mx-values \
  --guest-root /path/to/guest --link
```

The direct object builds target x86-64 macOS 10.15. The common builder now uses
11.0, matching the minimum advertised by the public release libraries, and
preserves `-Wall -Wextra -Werror`. Neither target choice proves OS-version coverage.

## 8. Passing evidence

All three Foundation probes compile to real x86-64 Mach-O objects. Together with
the three Wave 03 runtime probes, **six original programs link successfully**
against extracted public Darling release libraries using LLD 19.1.7.

Release: [Darling v0.1.20260608](https://github.com/darlinghq/darling/releases/tag/v0.1.20260608),
asset `debs_20260608.zip`, 118,018,438 bytes; SHA-256
`27469ef3932da2e91dd7fb34b70e3628a3e54b7af9fb5480051f44af35eca1fd`,
verified against GitHub's published digest. Contained packages are named
`0.1.20260609~noble`. Packages were extracted to a private workspace directory;
they were not installed system-wide. These are **older-release link results**,
not behavioral validation of the current Maclinx checkout or its changes.

## 9. Failures

The default installed guest tree remains absent. Initially specifying
`-ldispatch` failed because that public release exposes dispatch through
libSystem's reexport. Linking against the public libSystem umbrella resolved
the imports without fabricated symbols or changing the test.

## 10. Not executed

No guest assertions ran. The unmodified release launcher reported its setuid-root
installation requirement. A separately built current launcher/loader with the
older release server was tried with `DARLING_ROOTLESS=1` and a private `DPREFIX`;
it reported `Failed to temporarily drop group privileges`, then the external
20-second bound terminated the attempt (137). That mixed-version experiment
does not diagnose a current-framework defect or establish runtime compatibility.

## 11. Review and corrections

Independent review found that scheduling assertions buffered by `printf` could
be lost when the watchdog called `_exit`. The probe now checks unbuffered stdout
setup before its assertions. Builder regressions cover zero-exit/no-output,
stale artifacts, malformed Mach-O, missing compilers, nonzero compiler status,
guest-absolute symlinks and absent guest roots. Assertions were not weakened.
Review also tightened empty-string and empty-data assertions to require a
non-null object; Objective-C messaging to `nil` must not produce a false pass.

## 12. Limits

Compilation and linking establish declared ABI availability for these programs.
They do not prove ownership, scheduling, locale, timer or document behavior.
The undo discrepancy remains source evidence plus a pending executable regression.

## 13. Dependencies and cleanup

Guest execution needs a matching, operational native launcher/server and guest
runtime with an appropriate Linux execution environment. After the bounded
private-prefix attempt, inspection found no surviving processes with executables
in that experiment's extracted root. No shared guest or host settings changed.

## 14. Next work

Wave 05 builds the original Maclinx Studio Reference Workload using the verified
header/link path: AppKit lifecycle, timeline, mixer, controls and document data.
The workload must keep link and GUI-execution results separate.

## 15. Instructions for continuation

Use disjoint ownership for view/controller code, project serialization and signal
fixtures. Define interfaces before integration. Compile through the source SDK,
link against the explicitly identified library tree, and retain genuine runtime
blockers. Reuse the strict Foundation contracts when a matching guest is available.
