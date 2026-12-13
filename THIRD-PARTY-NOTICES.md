# Third-Party Notices and Redistribution Review

This document summarizes third-party notices for Companion Core.

The CJK bitmap fonts were generated from Noto Sans CJK SC 2.004 (Copyright Adobe and Google; SIL Open Font License 1.1), with Font Awesome icons in the general font. See `u5/third_party/lvgl-8.3.0/src/font/OFL.txt` and `LICENSE-Font-Awesome.txt` in the same directory. The legacy LVGL C symbols are retained for compatibility.

## 1. Publication Exclusions (Confirmed Absent from Clean Release Snapshot)

The following items are excluded from the clean top-level publication source snapshot:

1. **LVGL sample Arial fonts** (excluded because font provenance/redistribution clearance is not established):
   - `u5/third_party/lvgl-8.3.0/examples/libs/freetype/arial.ttf`
   - `u5/third_party/lvgl-8.3.0/src/extra/libs/freetype/arial.ttf`
2. **Bundled example PEM private keys** (excluded to keep all private key material out of public trees):
   - `s3/managed_components/espressif__esp_websocket_client/examples/target/main/certs/client_key.pem`
   - `s3/managed_components/espressif__esp_websocket_client/examples/target/main/certs/server/server_key.pem`
3. **Host-specific / generated build state**:
   - `s3/dependencies.lock` (contains host-absolute local component paths)
   - `u5/target/.mxproject` (generated CubeIDE metadata)
   - `client/android/local.properties` and one-off prototype migration scripts `client/android/design/fix-v15.py` through `fix-v18.py`

## 2. S3 Prebuilt Static Archives

Reference S3 link map: `s3.map`
- Source commit: `f1e12eb720a7e15637cea8cd8dc22c7160273f91` (`s3-cota-c3-gf1e12eb720a7`)
- Link map SHA-256: `f98cfa0d519b699f8ee25775d93a1ec29c31dfc98e1b980a9f0343175aad9526`
- Total `managed_components` prebuilt static archives on `LOAD` lines: **19** (across 6 components; `espressif__esp_codec_dev`'s `zl38063` archive is **not** loaded).

| Component | Version | License / Condition | Loaded Prebuilt Archives (ESP32-S3) & SHA-256 |
|---|---|---|---|
| `espressif__bmi270_sensor` | `0.1.2` | Apache-2.0 (`license.txt`) | `5.5/esp32s3/libbmi270_sensor.a` (`37c042129d92b0ee4710926d79f47af707ba50d9b4cfe97bd43d9cd188b1d9d7`) |
| `espressif__esp_audio_codec` | `2.5.0` | **Espressif Modified MIT License** (`LICENSE`) — **Espressif Systems products only** | `lib/esp32s3/libesp_audio_codec.a` (`4c5d764b3fdcbc75ba727b2cb5db1609363f2eeb4cd62467b74b03234780f3e6`)<br>`lib/esp32s3/libesp_audio_simple_dec.a` (`84c9a0977dbcba3bfc856e5c610fa13390b82b3fa7a07c0b6665847ef5ce2ec4`) |
| `espressif__esp_audio_effects` | `1.3.0~1` | **Espressif Modified MIT License** (`LICENSE`) — **Espressif Systems products only** | `lib/esp32s3/libesp_audio_effects.a` (`0c7bb1f3dc235bbd2c08d50166d389953933b95e21a7a5c6af872e0b3338c141`) |
| `espressif__esp_codec_dev` | `1.6.2` | Apache-2.0 (`LICENSE`); unused `device/zl38063` archive not linked | *(0 prebuilt archives loaded in final release link)* |
| `espressif__esp_new_jpeg` | `1.0.2` | **ESPRESSIF MIT License** (`LICENSE`) — **Espressif Systems products only** | `lib/esp32s3/libesp_new_jpeg.a` (`2d08f7ed9e0e265173e2a651bf889190db8cc172fa2dff6ef63ffa8c73d24cd8`) |
| `espressif__esp-dl` | `3.3.12` | MIT (`LICENSE`) | `fbs_loader/lib/esp32s3/libfbs_model.a` (`bb5b6ead89ce711cea218eca71070d2a5c70e35416c07109bdb467e35cec8234`) |
| `espressif__esp-sr` | `2.4.7` | **ESPRESSIF MIT License** (`LICENSE`) — **Espressif Systems products only** | `esp-tts/esp_tts_chinese/esp32s3/libesp_tts_chinese.a` (`7034c1075a464ae355eb4452d267e27831ecb519bf4629b85464be03796819f3`)<br>`esp-tts/esp_tts_chinese/esp32s3/libvoice_set_xiaole.a` (`3cf241ca026f7497fec3ea961e83a7e7ccdfc7fa5440811be5e71ebc964fb08e`)<br>`lib/esp32s3/libc_speech_features.a` (`599746f5218af280c0311ec216193312b2d611a2ddad6361bbad6d08aeb361a1`)<br>`lib/esp32s3/libdl_lib.a` (`c890add082d62fdfc349f8634a0746c37fd5a99745ea14c02e04f9d11c6d501f`)<br>`lib/esp32s3/libesp_audio_front_end.a` (`8ac73b097670f49c0839788b7efadbd714b518287548b2cff6df259c7164ef98`)<br>`lib/esp32s3/libesp_audio_processor.a` (`670639c3d136c7e3909aa90bcaac573600b7e98b6850be8fd5484b4cdea96dcc`)<br>`lib/esp32s3/libflite_g2p.a` (`2c58e1dd26b7d0215749bd7cd5df0a192d1ce587d49334d14983d9e52f3ddc7a`)<br>`lib/esp32s3/libfst.a` (`2b704c8c42d383c071aaadaa7f1e20f3dee0be445b2fff666e8844d26fd4cf7e`)<br>`lib/esp32s3/libhufzip.a` (`5744fcc2ba7ef8eff2b5d927fec889536d763b7b8fb2c6a6c9509560618de11d`)<br>`lib/esp32s3/libmultinet.a` (`8f7b29c8143c1ba1dedba70242877ec72150ba3a89e2cca3dcd86ca3b417fee9`)<br>`lib/esp32s3/libnsnet.a` (`7239ae17ece1483c33e60a6b01f5920168dbc9b1ee2ea77303d41220ac5e68b1`)<br>`lib/esp32s3/libvadnet.a` (`3f6c36d595ca6a280426ead2fdf007c54b33fd4f0e2adfe45267e674ab13c8aa`)<br>`lib/esp32s3/libwakenet.a` (`89d8636047dcf56b312f93ab22634ab19e32854af4308348b043bd5574345c63`) |

> **Hardware-Use Notice:** The components marked **Espressif Modified MIT License** or **ESPRESSIF MIT License** (`espressif__esp_audio_codec`, `espressif__esp_audio_effects`, `espressif__esp_new_jpeg`, `espressif__esp-sr`) grant rights **exclusively for use on/in conjunction with Espressif Systems products** (here, ESP32-S3). Redistribution or use of those libraries for non-Espressif hardware is prohibited. Their verbatim `LICENSE` files are preserved inside `s3/managed_components/<component>/LICENSE`.

## 3. Resolution of `espressif__dl_fft` (v0.7.0) License Discrepancy

- **Manifest declaration (`s3/managed_components/espressif__dl_fft/idf_component.yml`):** `license: MIT`, version `0.7.0`, upstream commit `04b6f53cb40d1806d8015534b447803e1af493d6` (`espressif/esp-dl`, `tools/dl_fft`).
- **File-level SPDX headers:** Four ISA assembly sources declare `SPDX-License-Identifier: Apache-2.0` (`Copyright (c) 2018-2025 Espressif Systems (Shanghai) CO LTD`, contributor `2024 f4lcOn`):
  - `s3/managed_components/espressif__dl_fft/base/isa/esp32s3/dl_fft2r_fc32_aes3.S`
  - `s3/managed_components/espressif__dl_fft/base/isa/esp32s3/dl_fft4r_fc32_aes3.S`
  - `s3/managed_components/espressif__dl_fft/base/isa/esp32/dl_fft2r_fc32_ae32.S`
  - `s3/managed_components/espressif__dl_fft/base/isa/esp32/dl_fft4r_fc32_ae32.S`
- **Disposition:** Both MIT and Apache-2.0 are permissive and mutually compatible. Because `espressif__dl_fft` ships no standalone `LICENSE` file in the component directory, this notice preserves both its upstream MIT declaration (from `espressif/esp-dl`) and the Apache-2.0 attribution/headers on the four assembly files.

## 4. Embedded Lua License Notice (`georgik__lua`)

`s3/managed_components/georgik__lua` carries its license directly inside `lua/lua.h` (lines 527-548). Reproduced verbatim:

```text
Copyright (C) 1994-2024 Lua.org, PUC-Rio.

Permission is hereby granted for use, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## 5. Additional Third-Party Components

### S3 Managed & Vendored Components
All remaining ESP-IDF managed components under `s3/managed_components/` retain their upstream `LICENSE` / `license.txt` files, including:
- `esp-idf-lib__dht` `1.2.0` (BSD-3-Clause), `esp-idf-lib__esp_idf_lib_helpers` `1.4.2` (ISC)
- `espressif__bme690` `1.1.0`, `espressif__button` `4.2.3`, `espressif__cjson` `1.7.19~2` (MIT), `espressif__cmake_utilities` `0.5.3`, `espressif__esp_asrc` `1.0.1`, `espressif__esp_audio_simple_player` `0.9.6~1`, `espressif__esp_board_manager` `0.6.2`, `espressif__esp_boards` `0.5.3~1`, `espressif__esp_cam_sensor` `2.4.0`, `espressif__esp_jpeg` `1.3.2`, `espressif__esp_sccb_intf` `1.0.0` (Apache-2.0), `espressif__esp_websocket_client` `1.8.0` (example private keys excluded), `espressif__esp-dsp` `1.8.0`, `espressif__esp32-camera` `2.0.16`, `espressif__gmf_audio` `0.8.3`, `espressif__gmf_core` `0.8.4`, `espressif__gmf_fft` `1.0.0`, `espressif__gmf_io` `0.8.1`, `espressif__human_face_detect` `0.4.2` (MIT), `espressif__human_face_recognition` `0.3.2` (MIT), `espressif__i2c_bus` `1.5.2`, `espressif__ir_learn` `0.1.1`, `espressif__knob` `1.1.0`, `espressif__led_strip` `3.1.1`, `espressif__mcp-c-sdk` `2.0.1`, `espressif__mdns` `1.13.1`, `espressif__ramfs` `0.1.0`, `espressif__usb_host_uvc`, `tda-2030__claw_video`.
- `s3/components/cota_cbor/vendor/` (tinycbor, MIT — `LICENSE` retained).

### U5 Firmware Third-Party Components
- **STM32U5xx HAL Driver & CMSIS** (`u5/target/Drivers/`): BSD-3-Clause / Apache-2.0 (`LICENSE.md`, `LICENSE.txt` retained).
- **FreeRTOS Kernel 11.2.0** (`u5/third_party/freertos-kernel-11.2.0/`): MIT (`LICENSE`, `LICENSE.md` retained).
- **MCUboot 2.4.0** (`u5/third_party/mcuboot-2.4.0/`): Apache-2.0 (`LICENSE`, `NOTICE` retained) + **TinyCrypt** (BSD-3-Clause, `ext/tinycrypt/LICENSE` retained).
- **LVGL 8.3.0** (`u5/third_party/lvgl-8.3.0/`): MIT (`LICENCE.txt` retained; sample `arial.ttf` fonts excluded from publication).

### Root Shared & Host Test Dependencies
- **`third_party/slvdev_esp32_ai/`**: `runtime/llm.h` and `runtime/bpe_tokenizer.h` from `slvDev/esp32-ai` (`8b56d42b`), MIT (`LICENSE.txt` and `NOTICE.md` retained).
- **`third_party/unity/`**: Unity C unit-test framework, MIT (`LICENSE.txt` retained).

### Android Companion Console (`client/android/`)
Built with Gradle using standard Maven/Google dependencies declared in `client/android/gradle/libs.versions.toml` (Kotlin, AndroidX Core/Activity/Compose/Material3/Biometric, Material Components, OkHttp, Coroutines, JUnit) — all Apache-2.0 or EPL-1.0 (test-only JUnit), fetched at build time and not vendored as binaries in source snapshots.
