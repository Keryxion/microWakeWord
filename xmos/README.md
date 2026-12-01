# microWakeWord on XK-VOICE-L71

For Home Assistant Voice Preview Edition use the [NC-VOICE-KIT target and ESP32 host configuration](vpe/README.md).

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

The host supplies native 24 kHz mono speaker PCM in slot 0 (left) on the XK-VOICE-L71 I2S input. Use two 32-bit slots per frame, continuous 24 kHz LRCLK and 1.536 MHz BCLK. The second input slot may carry silence or duplicate slot 0. During idle playback send digital silence and keep the clocks running.

Tile 1 converts the speaker reference from 24 to 16 kHz with the XMOS 96-tap rational FIR. AEC uses that one reference to estimate a separate echo path for each 16 kHz PDM microphone. The SDK uses one mic during startup delay estimation. In normal operation both cleaned mics feed the two-input interference canceller on tile 0. The first processed channel feeds ASR at 16 kHz throughout playback. A separate FIR converts the outgoing processed audio to 24 kHz for the shared I2S bus. The host drives speaker playback.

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

An XS3 callback replay converted 360 two-slot I2S frames to 240 DSP frames and converted 240 DSP frames back to 360 I2S frames. Both directions matched the SDK rational FIR sample for sample on the test input.

A native replay using the port, the reference XMath backend and Keryxion’s local Arya benchmark triggered on 8 of 24 positive clips (9 events) and 0 of 24 negatives. The TensorFlow Lite reference interpreter with the training frontend produced the same aggregate counts at the published cutoff. This sample shows missed positives at the default operating point.

A separate native Stage 1 test sent one mono speaker signal through a different gain and delay for each simulated microphone, put unrelated audio in the unused I2S slot, and added near-end audio during playback. Both microphone outputs remained active during double-talk. Across 500 frames the test observed zero samples at the Q31 limits. Physical reference latency, sustained scheduling, acoustic suppression and clipping on the XK-VOICE-L71 still require a board capture.
