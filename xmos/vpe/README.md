# Home Assistant Voice Preview Edition

The XU316 clocks two independent I2S buses. The ESP32 sends mono playback to the TLV320AIC3204 and the XU316 reference input over a 24 kHz bus with two 32-bit slots. On the schematic GPIO10 connects through R96 to I2S_DIN_SEC, feeding the codec’s secondary data input and XU316 X1D00 through R60. Send the same mono signal in both slots. At 24 kHz the bit clock is 1.536 MHz. The XU316 decimates slot 0 to 16 kHz and fits a separate echo path from that speaker to each PDM microphone. The Voice PE fixed-delay AEC runs during playback and silence. Both microphones continue through the stock interference cancellation, noise suppression and AGC pipeline. The selectable processed audio taps return to the ESP32 at 16 kHz on the second bus.

Without a loaded FIR profile, tile 1 runs the selected wake word on microphone 1 after AEC, the same tap the stock host selects for local wake detection by default. Each audio brick contains 240 samples. A lower-priority detector task takes bricks from a bounded queue. If the detector falls behind, capture continues and the detector resets its temporal state at the next discontinuity. Tile 0 exposes the latest wake event on the existing I2C control interface. The board's I2C DFU service and selectable microphone taps remain available.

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

The 24 kHz image reports version 1.5.0. Stock Voice PE ESPHome expects 48 kHz and configures the DAC over I2C at 0x18. The companion patches set the playback pipelines to 24 kHz, request mono media, and program MDAC to 4. With a 24.576 MHz MCLK, NDAC 2 and DOSR 128, this yields 24 kHz. The host polls the XMOS wake event and passes the selected keyword label to the existing mute, timer and assistant handling.

The following commands prepare the board package and the local codec component.

```sh
git clone https://github.com/esphome/home-assistant-voice-pe.git voice-pe-host
git -C voice-pe-host checkout c16a4d010f39b06e6b14ef9aea85e2f5f280e20a
git -C voice-pe-host apply "$MICROWAKEWORD_ROOT/xmos/vpe/esphome-host.patch"
git clone --depth 1 -b 2026.10.1 https://github.com/esphome/esphome.git esphome-source
git -C esphome-source apply "$MICROWAKEWORD_ROOT/xmos/vpe/aic3204-24k.patch"
mkdir -p voice-pe-host/vpe-components
cp -R esphome-source/esphome/components/aic3204 voice-pe-host/vpe-components/
cp -R "$MICROWAKEWORD_ROOT/xmos/vpe/xmos_wake" voice-pe-host/vpe-components/
```

Use the patched YAML as your Voice PE package, preserving the device's Wi-Fi, API encryption and OTA settings. Build and install that ESP32 configuration with your normal ESPHome workflow. Its `voice_kit.firmware` entry pins the matching upgrade URL, version and MD5. When using a locally rebuilt XMOS binary, serve that binary and update the URL and MD5 together. Restoring the stock ESPHome package restores the stock codec settings and pins the official XMOS image again.

For other ESP32 firmware, poll XU316 address 0x42. Write the three bytes `F1 D0 05`, then read five bytes. A successful response is `00 keyword score sequence_lo sequence_hi`. Keyword 1 denotes the active model, the score uses units of 1/256 and the 16-bit sequence increments once per event. Establish a baseline at connection and act on a changed sequence. Preserve the host's mute handling.

## Choose a wake word at boot

Hey Arya is the default. The ESP32 bundles Keryxion’s **hey_arya.tflite** and keeps one optional user model in NVS. Each time the XU316 boots, the ESP32 transfers the selected model into tile 1 SRAM over I2C. Only the active model uses XMOS memory. The audio pipeline can run while the upload proceeds. A new install takes effect on the next device boot.

Install `aioesphomeapi` (the version installed with ESPHome 2026.11.1 supports action responses). Set `ESPHOME_API_KEY` to the device’s native API encryption key in your environment. From the fork checkout, run one of the following:

```sh
# Manifest references a local .tflite file in the same directory.
python xmos/vpe/upload_wake_model.py voice-pe.local --model ./hey_penny.json

# Alternatively, supply the binary, reported keyword and operating point.
python xmos/vpe/upload_wake_model.py voice-pe.local --model ./my_word.tflite --label "My word" --cutoff 0.90 --window 5

# Restore Hey Arya on the next boot.
python xmos/vpe/upload_wake_model.py voice-pe.local --clear
```

Wait for the device to confirm the save, then reboot the Voice PE. Upload and save use the ESPHome API. The ESP32 checks the supplied file and CRC before replacing the stored model. An interrupted installation leaves the previously committed model in place. The boot loader retries using the byte offset acknowledged by the XU316. A rejected interpreter initialization disables XMOS wake detection for that boot. Clear or replace the saved model and reboot. Jack profiles and wake models are independent.

**Compatibility.** Supply a trusted microWakeWord streaming TFLite v3 model of at most 65,536 bytes, using the existing 16 kHz frontend, 10 ms feature step, int8 input `[1,3,40]` and a single uint8 probability with scale 1/256 and zero point 0. The graph must fit the 32,768-byte TFLM arena and the 13 registered operations in `modules/asr/microwakeword/src/runtime.cc`. The smoothing window supports 1–32 predictions. ESP32 validation checks FlatBuffer structure, operator types and the tensor interface. Final tensor allocation runs on the XU316. The host reports the selected label to Home Assistant.

For a different host, read resource `F1`, command `D2`, length 6 for status, state and the next little-endian uint32 byte offset. States 0–4 mean idle, receiving, initializing, ready and rejected. State 5 means the receiver is starting. Write `F1 53 10` and four little-endian uint32 values (size, IEEE CRC32, probability cutoff in Q16, smoothing window). Write chunks with command `54` containing a little-endian uint32 offset and 1–192 data bytes. Use the acknowledged offset to retry. The final chunk starts validation and interpreter initialization. Reboot the XU316 to load a different model.

## Bench verification

During far-end-only playback and double-talk, measure GPIO7 LRCLK at 24 kHz and GPIO14 LRCLK at 16 kHz. Capture both return taps, count samples over time and inspect clipping, residual echo and near-end speech. Check the I2C version and confirm a wake event during playback. Physical board behavior and DFU recovery require a hardware test.

The XTC 15.2.1 XS3 replay detected keyword 1 once in an 86-brick positive recording, with score 234/256. The maximum measured inference brick took 420,989 reference ticks (4.21 ms). This replay excludes audio I/O, RTOS scheduling and acoustic effects. XTC cannot infer stack bounds through all indirect TFLM calls. The detector reserves 12 KiB of task stack; check stack high-water and minimum free heap during the board test.

## Runtime beamforming and the 3.5 mm jack

The ESP32 stores two independent FIR profiles in preferences, one for the front speaker and one for the jack. Both start in bypass, so the wake detector uses post-AEC microphone 1 until a profile is supplied. The host uses the debounced GPIO17 jack state at boot and during use. Plugging in an external speaker selects the jack profile. Unplugging restores the internal profile. Both microphones and playback-reference AEC continue operating in either mode.

In Home Assistant, call the device's ESPHome action ending in `set_beam_profile`. Set `external_jack` to false for the internal speaker or true for the jack. Supply `mic0` and `mic1` as equal-length integer arrays of 1 to 32 signed Q15 taps per mic (−32768 through 32767), newest sample first at 16 kHz. Empty arrays restore bypass for that route. You can update the inactive route in advance. The following action data clears a previous external-speaker calibration:

```yaml
external_jack: true
mic0: []
mic1: []
```

The host verifies the selected profile against the XU316, retries a mismatch, and reapplies it after an XMOS reset. ESPHome's normal preferences flush interval applies when saving changes across ESP32 restarts. A changed filter takes effect at an ASR brick boundary and clears FIR and detector history. Repeated writes of the same packet leave that history intact. The profile affects the wake detector; the ESP32 voice stream continues to use its selectable processing taps.

### Other host implementations

At I2C address 0x42 write resource 0xF1, command 0x51, length 129, followed by one complete 129-byte profile. Byte 0 is the tap count (0 means bypass). Bytes 1–64 hold 32 little-endian signed 16-bit coefficients for mic 0. Bytes 65–128 hold the mic 1 coefficients. Zero-fill unused taps. Invalid length or a count above 32 rejects the whole write. Read back the last accepted packet with `F1 D1 82` followed by a 130-byte read (status byte, then profile). Readback acknowledges receipt; the detector switches at its next processed brick.

### Calibration builds

`VPE_ASR_BEAMFORM` defaults to ON and includes the runtime control. `VPE_RAW_MIC_RETURN` defaults to OFF. Enable raw return to record simultaneous unprocessed mic 0 and mic 1 on the ESP32 return slots. The two switches are independent. With FIR support enabled, normal and raw builds report 1.5.0 and 1.5.1. With support compiled out they report 1.5.2 and 1.5.3. For a custom image pair its DFU URL, version and MD5 in the host configuration.

1. Record a known sweep at several playback levels with both raw mics at unity gain. For the internal profile, use the assembled unit in its normal orientation with the front grille (7) as the orientation reference. For an external profile, measure the actual external speaker in its intended position.
2. Repeat with an independent talker or reference speaker in front and to either side. Fit two causal FIRs that reject playback while preserving near-end speech. Quantize with headroom. The XU316 sums the two convolutions in 64 bits, rounds and saturates the result to 16-bit PCM.
3. Load the measured profile via the ESPHome action. Compare it against bypass using identical playback, near-end speech and double-talk recordings. Check wake hits, false wakes, clipping, dropped bricks and the 15 ms scheduling budget. Recheck both routes after plugging, unplugging and rebooting.

No measured internal or external speaker coefficients are bundled.
