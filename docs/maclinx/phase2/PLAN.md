# Phase 2: execute and qualify the current runtime

Phase 2 starts from `7e4f9c17c97df6db2f5b9c5e96e178d1adb2d722` on
`master`. The long-term goal remains general macOS application compatibility
on Linux. All new implementation and test inputs use public contracts and
original workloads. Logic Pro is not a development input or a demonstrated
supported application.

## First milestone

Build a coherent current launcher, server, loader and guest runtime, install
them in an owned environment, and execute the existing original Mach,
dispatch, Objective-C and CoreFoundation probes. A successful compilation,
link, package creation or native helper test does not satisfy this milestone.

The existing full package workflow remains a separate gate. A focused Linux
runtime lane should reduce the time to first guest assertion without changing
the package workflow's scope, approvals or qualification requirements.

## Acceptance sequence

| Gate | Required evidence |
| --- | --- |
| P2-01 | Fresh Linux host regression, exact source revision and tool versions. |
| P2-02 | Current pinned build with ordinary undefined-symbol checking and complete configure/build/install logs. |
| P2-03 | Verified installation identity tying launcher, server, loader and critical runtime libraries to the tested build. |
| P2-04 | Probe-specific, nonempty assertion summaries; conflicting, unrelated or malformed PASS output rejected. |
| P2-05 | Original Mach, dispatch, Objective-C and CoreFoundation assertions execute in the matching guest. |
| P2-06 | General Audio Unit dispatch and HAL forwarding behavior covered by independent contracts. |
| P2-07 | Process-local MIDI behavior and ownership expanded only within documented and executable bounds. |
| P2-08 | Complete current graphics/audio/media owners build and their original guest probes execute. |
| P2-09 | Studio project, render/import/export and playback/capture lifecycle assertions execute through public APIs. |
| P2-10 | Actual captured audio, display and hardware measurements qualify their own named configurations. |

An unavailable prerequisite is recorded as blocked; it is not converted into
an assertion pass. Native production-source tests, original application-helper
tests, Mach-O build results, guest behavior and hardware measurements retain
separate evidence categories.

## Agent campaign

The user requested 100 agents. The execution environment permits three worker
agents alongside the coordinator. Workers are spawned in successive batches,
with explicit ownership, independent review and integration between dependent
tasks. The campaign ledger records actual spawned identities and outcomes;
unstarted assignments are never counted as completed agents.

Work proceeds through baseline/runtime infrastructure, audio contracts, MIDI,
numerical/media behavior, Studio integration, CI, independent review and
evidence closeout. Concrete failures discovered by earlier workers determine
later assignments. A new export is not accepted merely because it links.

## Provenance and limits

Repository `AGENTS.md` and the public Darling guest-testing guide govern the
work. Public Apple API documentation is used to establish signatures,
availability and semantics; independently written tests exercise those
contracts. No proprietary application, installer, restricted implementation,
application-specific workaround or licensing bypass is part of this campaign.

The initial checkout has no installed Darling runtime, display session or
audio device. These are environment observations, not framework defects. The
coherent build/runtime milestone remains open until its required evidence is
obtained.
