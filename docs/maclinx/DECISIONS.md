# Engineering decisions

| Decision | Reason and consequence | Evidence |
| --- | --- | --- |
| Preserve the existing `master` branch and Darling architecture. | Compatibility fixes belong in inherited public layers; a replacement runtime would discard working behavior and widen risk. | ARCHITECTURE.md; Waves01–10. |
| Use three reusable independent workers and 100 documented packages. | Real independent contexts provide ownership/review without pretending 100 agents were created. | ASSIGNMENTS.json; specialist and peer-review reports. |
| Keep all original submodule pins. | URL repair restores access; source changes require published dependency revisions before a gitlink update. | Wave03; Foundation undo blocker. |
| Separate implementation status from validation context. | Source, native behavior, Darwin compile, library link, guest execution and physical measurements answer different questions. | inventory/model.py and its tests. |
| Add a fast Linux contract gate beside the full build. | Actual production helpers and diagnostic regressions give bounded feedback; they do not replace package/runtime validation. | tests/maclinx/CMakeLists.txt; maclinx-contracts.yml. |
| Keep diagnostics opt-in and outside production paths. | Captured metadata/logs and original fixtures support reproducible diagnosis without invasive instrumentation. | Wave02. |
| Build against actual source SDK declarations and real lower libraries. | Guessed declarations or success stubs could conceal ABI and dependency failures. | guest.py; BUILD_STATUS.md. |
| Use isolated current-source probes when a whole graphics link is blocked. | Actual tested owners can be linked without suppressing missing symbols in the full framework; scope stays explicit. | Waves08–09 build evidence. |
| Retain PulseAudio as default; native PipeWire remains opt-in. | A PipeWire host can use pipewire-pulse while the experimental direct backend gains lifecycle/clock qualification. | Wave06. |
| Put listener lifetime in the common registry. | Snapshot ownership and allocation-free retirement fix both block and legacy callers at their shared layer. | Wave06 review and allocation regression. |
| Keep AUv2 dispatch and component ownership in AudioToolbox. | Higher callers must observe the same public selector/lifetime contracts; original plugins are fixtures, not framework shortcuts. | Wave07. |
| Start CoreMIDI with bounded process-local routing. | Correct packet ABI, ownership and disposal are testable prerequisites for hardware/interprocess transport. | Wave07; CoreMIDI README. |
| Preserve CV and CM attachment empty-result differences. | Shared attachment storage does not erase the two public API contracts or allocation-failure semantics. | Wave08 review. |
| Rebuild all CoreVideo owners after private layout changes. | Mixing old and new internal object layouts is not a supported installation. | Wave08. |
| Extend existing vDSP and use independent mathematical oracles. | Correctness and C/C++ ABI precede optimization; generic export counts do not establish numerical functions. | Wave09. |
| Use portable limbs for production time and 128-bit arithmetic for its oracle. | Production retains i386 buildability while the test avoids duplicating the implementation. | Wave09 timing evidence. |
| Delegate AV PCM formatting/conversion to lower public APIs. | Applications entering AudioConverter directly must observe the same implementation and error behavior. | Wave09 audio and peer review. |
| Make Studio an original compact API workload. | It connects frameworks and exposes real errors without recreating proprietary UI, instruments or application behavior. | tests/maclinx/appkit and integration. |
| Publish exact committed trees through the authenticated connector. | Shell fetch works but shell push lacks credentials; Git tree equality preserves reviewed content and fast-forward history. | HANDOFF.md; published commit history. |

No decision authorizes application-specific identity checks, unsupported
success returns, weakened assertions or unverified runtime/performance claims.
New public behavior follows documented contracts and original tests. Existing
licenses, provenance and the repository's restricted-source rules remain in
force; this campaign adds no crypto implementation.
