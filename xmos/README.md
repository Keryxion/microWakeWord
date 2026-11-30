# microWakeWord on XK-VOICE-L71

This port integrates Keryxion’s released Arya streaming int8 model with the XMOS XCORE-VOICE v2.4.0 FFVA integrated design. The SDK patch applies to commit `55adebf3ccc4dda08adc828bb8c1b9932c48d9fb`. The ESPHome Voice Kit firmware has a different board and application tree.

## Build

From a checkout of this fork, initialize the two pinned source dependencies. In an XTC toolchain shell run the following commands. The SDK directory should be a fresh checkout.

```sh
git submodule update --init --recursive
export MICROWAKEWORD_ROOT="$PWD"
git clone --branch v2.4.0 --depth 1 https://github.com/xmos/sln_voice.git sln_voice
cd sln_voice
git -c url.https://github.com/.insteadOf=git@github.com: submodule update --init --recursive
git apply "$MICROWAKEWORD_ROOT/xmos/sln_voice.patch"
python3 -m venv .venv
. .venv/bin/activate
pip install -r requirements.txt
cmake -B build --toolchain=xmos_cmake_toolchain/xs3a.cmake -DMICROWAKEWORD_ROOT="$MICROWAKEWORD_ROOT"
cmake --build build --target example_ffva_int_microwakeword -j4
```

From the SDK build directory, flash the application to the onboard QSPI through an attached xTAG.

```sh
cd build
xflash --force --quad-spi-clock 50MHz --target-file ../examples/speech_recognition/XK_VOICE_L71.xn example_ffva_int_microwakeword.xe
```

## Audio and detection

The speaker program is 24 kHz mono. This XK-VOICE-L71 build uses the SDK’s 48 kHz I2S transport. The host resamples playback for that bus and supplies the actual speaker feed in slot 0 (left), with continuous clocks and digital silence when idle. Slot 1 may be silent or duplicate slot 0. Tile 1 decimates slot 0 to 16 kHz and uses that single reference to cancel the speaker echo separately in each of the two PDM microphones. The SDK uses one microphone during startup delay estimation. During normal operation both cleaned microphones reach the two-input interference canceller on tile 0. NS and AGC process its output, and ASR receives mono 16 kHz PCM throughout playback. The host drives playback. A native 24 kHz I2S link would require different rate conversion and codec clock settings.

The ASR consumes 240-sample bricks. Overlapping 30 ms windows advance every 10 ms. XMath computes the real FFT. The training frontend’s Mel filterbank, noise reduction, PCAN and log stages generate 40 features per step. The interpreter runs every three feature rows. Five consecutive output scores contribute to the average and a rising crossing of the manifest cutoff emits keyword ID 1. The score uses the model’s unsigned 1/256 probability units. Sample indices describe the 150 ms decision window. The model and interpreter arena reside in tile-local SRAM.

## Simulator replay

Build `mww_asr_replay` with the same configuration. The harness checks silence, resets model and frontend state, and prints detection events for 16 kHz mono signed 16-bit little-endian PCM on standard input.

```sh
cmake --build build --target mww_asr_replay -j4
xsim build/modules/asr/microwakeword/mww_asr_replay.xe < recording.pcm
```

On hardware, capture processed I2S output during far-end-only playback and simultaneous near-end speech. Check continuous frame delivery, reference alignment, residual echo, clipping and keyword events while the host plays audio.

## Verification

XTC 15.3.0 with `xmos-ai-tools==1.4.2` built the two-tile target. In an isolated XS3 simulator run, a silence brick that invoked the model took 4.03 ms and the following brick took 0.35 ms. The model runs every 30 ms. These timings exclude RTOS scheduling and the other FFVA stages.

A native replay using the port, the reference XMath backend and Keryxion’s local Arya benchmark triggered on 8 of 24 positive clips (9 events) and 0 of 24 negatives. The TensorFlow Lite reference interpreter with the training frontend produced the same aggregate counts at the published cutoff. This sample shows missed positives at the default operating point.

A separate native Stage 1 test sent one mono speaker signal through a different gain and delay for each simulated microphone, put unrelated audio in the unused I2S slot, and added near-end audio during playback. Both microphone outputs remained active during double-talk. Across 500 frames the test observed zero samples at the Q31 limits. Physical reference latency, sustained scheduling, acoustic suppression and clipping on the XK-VOICE-L71 still require a board capture.
