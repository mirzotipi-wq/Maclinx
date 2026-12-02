# Phase 2 worker guide

Read the repository `AGENTS.md` in full. The coordinator assigns each worker a
specific implementation or independent review scope. Changes belong in the
lowest appropriate layer and must follow public contracts. Test fixtures are
original; no proprietary application or restricted implementation is an input.

## Shared checkout

Only edit files assigned to the task. Other agents share the checkout. Do not
revert, stage, commit or publish another worker's changes. The coordinator owns
integration, Git operations and final evidence. Read-only reviewers report
reproductions and exact paths before a separate fix assignment.

Place temporary evidence under the current conversation workspace's
`agentwork/<assignment>/` directory, or a task-specific temporary directory.
Do not reuse another conversation's checkouts, build products or caches.

## Meaningful evidence

Identify whether a check executes production code, a platform adapter, an
application helper, a cross-compiled object or an actual guest. Show a failing
baseline for concrete defects when practical. Preserve negative cases and
existing acceptance gates. Do not equate test counts or exports with supported
applications or hardware performance.

The current Linux host lane supports GCC and Clang. AU host contracts require
Clang's public Blocks declarations. The Clang lane also builds and requires the
actual signer and page-signature checker. Local leak scanning is unavailable
under this task's tracing environment; a locally documented
`ASAN_OPTIONS=detect_leaks=0` retains ASan/UBSan and must not be copied into CI.

Read the public Darling guest-testing skill before runtime work. Own the
installation and prefix, bound execution, preserve complete logs, and stop
only processes belonging to the run. Successful compilation or linking is
reported separately from executed API assertions.

## Handoff

Return changed or inspected paths, concrete findings, commands and observed
results, relevant public sources, remaining limitations and dependency tasks.
An audit with no finding should state its scope and evidence. The campaign
ledger counts actually spawned agents and records their real outcomes.
