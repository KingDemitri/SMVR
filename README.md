# SMVR

Key-locked grain smear. SMVR takes grains of whatever you feed it (some shifted an octave
or a fifth), snaps everything onto the key and scale you choose, puts a dark reverb and a
tempo-synced echo behind it, and gates the result to the notes you play.

## Install

Download the build for your system from the latest run under **Actions**:

- **Windows:** `SMVR-Windows-VST3`. Unzip it and copy `SMVR.vst3` to
  `C:\Program Files\Common Files\VST3\`. Close FL Studio first if you are replacing an older build,
  then rescan plugins.
- **Mac:** `SMVR-Mac-VST3-AU`. Copy `SMVR.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and
  `SMVR.component` to `~/Library/Audio/Plug-Ins/Components/`.

## Signal flow

1. **Grains**: pieces of the last half second or so of input, with random octave/fifth shifts,
   detune and stereo spread.
2. **Key lock**: a peak-locked phase vocoder moves every partial to the nearest note of the scale.
3. **Space**: dark 8-line reverb and a ping-pong echo synced to the host tempo.
4. **Rhythm**: the note gate opens on each note of your input and fades between notes; Punch lifts each attack.
5. **Output**: tone, low cut, width, mix (the dry sound is latency-aligned), output.

The key lock needs 2048 samples of look-ahead (4096 at 88.2/96 kHz); SMVR reports it to the host.

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SMVR_VST3
```

`-DSMVR_TESTS=ON` adds `smvr_tests`, a headless test app (run it under `xvfb-run` on Linux).
`tools/render.cpp` is an offline renderer for the engine alone.
