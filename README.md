# Companion Core

Companion Core combines STM32U5 and ESP32-S3 firmware with an Android console.

- STM32U5 runs the LVGL interface, sensor acquisition, and safety arbitration.
- ESP32-S3 serves the LAN console and integrates Xiaozhi and ESP-Claw.
- Companion Console supports PIN sign-in, live temperature, humidity, distance, and IMU readings, and administrator member management.

The signed Android APK was verified on Android 37. The production LAN gateway was exercised on the physical board pair for PIN sign-in, telemetry, and member management.

| Path | Role |
| --- | --- |
| `u5/` | STM32U5 firmware |
| `s3/` | ESP32-S3 firmware and web console |
| `contracts/`, `host/` | Shared protocols and policy |
| `client/android/` | [Companion Console](client/android/README.md) |

See [Releases](https://github.com/kan3k1-ken/dual-mcu-companion/releases) for the signed Android APK and [Third-Party Notices](THIRD-PARTY-NOTICES.md) for dependency terms.
