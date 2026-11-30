# Home Assistant Voice Preview Edition

The XU316 clocks two independent I2S buses. The ESP32 sends mono playback to the TLV320AIC3204 and the XU316 reference input over a 24 kHz bus with two 32-bit slots. On the schematic GPIO10 connects through R96 to I2S_DIN_SEC, feeding the codec’s secondary data input and XU316 X1D00 through R60. Send the same mono signal in both slots. At 24 kHz the bit clock is 1.536 MHz. The XU316 decimates slot 0 to 16 kHz and fits a separate echo path from that speaker to each PDM microphone. The Voice PE fixed-delay AEC runs during playback and silence. Both microphones continue through the stock interference cancellation, noise suppression and AGC pipeline. The selectable processed audio taps return to the ESP32 at 16 kHz on the second bus.

Tile 1 runs Arya on microphone 1 after AEC, the same tap the stock host selects for local wake detection by default. Each audio brick contains 240 samples. A lower-priority detector task takes bricks from a bounded queue. If the detector falls behind, capture continues and the detector resets its temporal state at the next discontinuity. Tile 0 exposes the latest wake event on the existing I2C control interface. The board's I2C DFU service and selectable microphone taps remain available.

## Build the XU316 image

Initialize the port's source dependencies. Clone the official Voice PE firmware, apply the board integration and build with XTC 15.2.1 (XMOS builder v3.0.0).

```sh
git submodule update --init --recursive
export MICROWAKEWORD_ROOT="$PWD"
git clone -b v1.3.1 https://github.com/esphome/voice-kit-xmos-firmware.git voice-pe-xmos
cd voice-pe-xmos
git -c url.https://github.com/.insteadOf=git@github.com: submodule update --init --recursive
git apply "$MICROWAKEWORD_ROOT/xmos/vpe/voice-kit.patch"
cmake -B build --toolchain=xmos_cmake_toolchain/xs3a.cmake -DMICROWAKEWORD_ROOT="$MICROWAKEWORD_ROOT"
cmake --build build --target create_upgrade_img_example_voice_pe_microwakeword -j4
```

The build produces `example_voice_pe_microwakeword.xe` and `example_voice_pe_microwakeword_upgrade.bin` under `build/`. The ESP32 transfers the upgrade binary into the XU316 upgrade slot over I2C. The `.xe` is for XTC debugging. The XK-VOICE-L71 flash command and preview images target a different board.

## Pair with ESPHome

The 24 kHz image reports version 1.3.2. Stock Voice PE ESPHome expects 48 kHz and configures the DAC over I2C at 0x18. The companion patches set the playback pipelines to 24 kHz, request mono media, and program MDAC to 4. With a 24.576 MHz MCLK, NDAC 2 and DOSR 128, this yields 24 kHz. The host polls the XMOS wake event and passes Arya to the existing mute, timer and assistant handling.

The following commands prepare the board package and the local codec component.

```sh
git clone https://github.com/esphome/home-assistant-voice-pe.git voice-pe-host
git -C voice-pe-host checkout c16a4d010f39b06e6b14ef9aea85e2f5f280e20a
git -C voice-pe-host apply "$MICROWAKEWORD_ROOT/xmos/vpe/esphome-host.patch"
git clone --depth 1 -b 2026.10.1 https://github.com/esphome/esphome.git esphome-source
git -C esphome-source apply "$MICROWAKEWORD_ROOT/xmos/vpe/aic3204-24k.patch"
mkdir -p voice-pe-host/vpe-components
cp -R esphome-source/esphome/components/aic3204 voice-pe-host/vpe-components/
```

Use the patched YAML as your Voice PE package, preserving the device's Wi-Fi, API encryption and OTA settings. Build and install that ESP32 configuration with your normal ESPHome workflow. Its `voice_kit.firmware` entry pins the matching upgrade URL, version and MD5. When using a locally rebuilt XMOS binary, serve that binary and update the URL and MD5 together. Restoring the stock ESPHome package restores the stock codec settings and pins the official XMOS image again.

For other ESP32 firmware, poll XU316 address 0x42. Write the three bytes `F1 D0 05`, then read five bytes. A successful response is `00 keyword score sequence_lo sequence_hi`. Keyword 1 is Arya, the score uses units of 1/256 and the 16-bit sequence increments once per event. Establish a baseline at connection and act on a changed sequence. Preserve the host's mute handling.

## Bench verification

During far-end-only playback and double-talk, measure GPIO7 LRCLK at 24 kHz and GPIO14 LRCLK at 16 kHz. Capture both return taps, count samples over time and inspect clipping, residual echo and near-end speech. Check the I2C version and confirm an Arya event during playback. Physical board behavior and DFU recovery require a hardware test.

The XTC 15.2.1 XS3 replay detected keyword 1 once in an 86-brick positive recording, with score 234/256. The maximum measured inference brick took 420,989 reference ticks (4.21 ms). This replay excludes audio I/O, RTOS scheduling and acoustic effects. XTC cannot infer stack bounds through all indirect TFLM calls. The detector reserves 12 KiB of task stack; check stack high-water and minimum free heap during the board test.
