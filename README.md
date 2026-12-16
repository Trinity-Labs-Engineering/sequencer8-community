# sequencer8

[Contributing](CONTRIBUTING.md) · [Software licence and exceptions](COPYING/COMMUNITY.md)

`sequencer8` is Groovebox's eight-lane sample instrument and MIDI sequencer.
It builds as a JUCE Standalone application (the JACK client is named
`sequencer8`), LV2, and VST3. Eight independently mapped MIDI notes trigger
stereo samples with four-voice overlap per lane. The transport loads, creates,
plays, loops, records, seeks, trims, and deletes Standard MIDI File sequences,
and sends played events to the MIDI output for downstream instruments.

## Build

```sh
JUCE_SOURCE_DIR=/path/to/JUCE ./build.sh native
```

If `JUCE_SOURCE_DIR` is omitted, CMake downloads JUCE 7.0.12. Cross-compile for
the Debian ARM64 target with an `aarch64-linux-gnu` toolchain and a synced
device sysroot:

```sh
GROOVEBOX_ARM64_SYSROOT=/path/to/debian-arm64-sysroot ./build.sh arm64
```

The target build is compiled but not executed on the development host.

For a fast core-only test build:

```sh
cmake -S . -B build-tests -G Ninja -DSEQUENCER8_BUILD_PLUGIN=OFF
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

## Licence and acknowledgements

[Licence, credits and third-party terms](COPYING/README.md)
