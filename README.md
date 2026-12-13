<h1 align="center">Companion Core</h1>
<p align="center"><strong>A desktop companion with a touchscreen, Chinese voice, and an Android console.</strong></p>
<p align="center">STM32U5 + ESP32-S3</p>
<p align="center">
  <a href="https://github.com/kan3k1-ken/dual-mcu-companion/releases/download/v1.0.0/companion-console-v1-release.apk"><strong>Download Android APK</strong></a>
  · <a href="#connect-the-android-console">Connect the app</a>
  · <a href="#how-it-works">How it works</a>
  · <a href="https://github.com/kan3k1-ken/dual-mcu-companion/releases/tag/v1.0.0">v1.0.0 release</a>
</p>

Companion Core is a two-board desktop companion you can talk to, use from its touchscreen, or check from your phone. The touchscreen gives the companion a face; the Android console shows what's happening on the device.

## Android Console

<p align="center">
  <img src="media/android-console-home.png" width="380" alt="Signed-in Android Console home with a mood card, board connectivity, temperature and humidity gauges, ToF distance, and MPU6050 tilt">
  <br><sub>The signed-in Android home screen, captured in the emulator with sample readings.</sub>
</p>

See the companion's mood and board connectivity alongside temperature, humidity, ToF distance, and MPU6050 tilt. Sign in with a device PIN; administrators can add members and set permissions for each account.

## Touchscreen

<p align="center">
  <img src="media/lvgl-face.png" width="320" alt="Happy companion expression in the LVGL interface">
  <img src="media/lvgl-menu.png" width="320" alt="LVGL touchscreen menu with Games, Settings, and Status tiles">
  <br><sub>The companion's face and touch menu, captured in the LVGL simulator.</sub>
</p>

The companion's expression follows its local emotion state. Use the touch menu to check sensor and network status, change settings, or play Snake.

## Voice and WeChat

Talk to the companion in Chinese through **Xiaozhi**, or use the **ESP-Claw** integration to interact over WeChat.

## Connect the Android console

1. Install the [signed v1.0.0 APK](https://github.com/kan3k1-ken/dual-mcu-companion/releases/download/v1.0.0/companion-console-v1-release.apk).
2. Put the phone and Companion Core on the same local network. Open the app and enter the ESP32-S3's LAN address under **Device address**.
3. If you're setting up a new device, select **First use · Create administrator**. Otherwise, sign in with your device PIN.
4. Open **Home** for sensor readings or **Admin** to manage members and permissions.

## How it works

| Component | Role |
| :--- | :--- |
| **STM32U5** | Drives the LVGL touchscreen, reads sensors, and owns safety decisions and local emotion state. |
| **ESP32-S3** | Runs Xiaozhi voice, ESP-Claw and WeChat, and the LAN API used by the phone. |
| **Android** | Connects to the S3 over the local network for sign-in, telemetry, and member management. |

The two boards exchange sensor readings, device state, and commands over UART using the [shared protocol](contracts/uart_protocol.h). A signed paired OTA path coordinates firmware updates across both boards, with [paired rollback](u5/docs/cota-paired-rollback-verification.md).

## Explore the source

| Area | Source |
| :--- | :--- |
| **STM32U5** | [`u5/`](u5/) · LVGL, sensor acquisition, and safety arbitration |
| **ESP32-S3** | [`s3/`](s3/) · Xiaozhi, ESP-Claw, and LAN services |
| **Android** | [`client/android/`](client/android/) · Companion Console and [build instructions](client/android/README.md) |
| **Shared code** | [`contracts/`](contracts/) · inter-board protocol and schemas; [`host/`](host/) · host-side support |

[Third-party notices](THIRD-PARTY-NOTICES.md)
