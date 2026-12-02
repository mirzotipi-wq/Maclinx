# Studio multi-framework integration workload

This directory contains the original application audio engine shared by the
AppKit Studio workload and a genuine Mach-O command-line contract probe.
It exercises public framework APIs; native helper tests have a separate scope.

- [STUDIO_AUDIO.md](STUDIO_AUDIO.md) documents engine ownership, media, queue,
  capture and MIDI behavior.
- [MIXING.md](MIXING.md) documents the shared stereo mixer, independent oracle,
  native PCM artifact and public-engine CLI.
- [Studio application](../appkit/README.md) documents controls and GUI smoke.
- [Wave 10](../../../docs/maclinx/waves/WAVE_10.md) records actual evidence.

## Genuine framework probe

`studio_integration_probe.cpp` uses `StudioAudio.cpp`, the original AU host/
plugins and shared mixer. Its default mode exercises offline rendering,
configuration revisions, invalid-input preservation, failed-media blocking,
public file import/export/reopen and float WAV headroom. It needs a working
Darwin guest even when no physical device operation is requested.

```sh
python3 tools/compatibility/guest.py --probe studio-integration \
  --build-dir /tmp/mx-integration --guest-root /path/to/actual/guest --link
```

Use the builder's bounded `--run` stage only with a matching operational
installation and actual signing tools. A successful link is not execution.
The default manifest requires the runtime JSON success marker and zero exit.
When invoking the actual guest executable separately, `--wav FILE` retains
the original export; `--play` and `--midi` opt into separately reported
device/virtual-endpoint checks. Optional unavailable prerequisites return 3,
assertion failures return 1, and successful executed assertions return 0.
Playback copied-frame observations include priming and never prove physical
output. Capture is available through the actual Studio UI/engine but is not
substituted by synthetic recording in this CLI.

## Native shared-helper tests

`studio_mix_tests.cpp` and `studio_audio_buffers.cpp` execute the same C/C++
helpers used by the application. They do not emulate AudioUnit, AudioQueue,
CoreMIDI, AppKit or any Darwin service.

```sh
cmake -S tests/maclinx -B /tmp/maclinx-contracts -DMACLINX_SANITIZERS=ON
cmake --build /tmp/maclinx-contracts --parallel 4
ctest --test-dir /tmp/maclinx-contracts --output-on-failure -R 'studio_(mix|audio_buffers)'
```

The complete campaign gate is the current `tests/maclinx` CTest suite; its
revision-specific results are recorded in the Phase 2 status. Source compilation,
library linking, native helper behavior, guest assertions and captured audio
remain distinct in every report. No proprietary application input is required.
