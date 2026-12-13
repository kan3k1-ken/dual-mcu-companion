<h1 align="center">Companion Core</h1>
<p align="center"><strong>A desktop companion with a touchscreen, Chinese voice, and an Android console.</strong></p>
<p align="center">STM32U5 + ESP32-S3</p>
<p align="center">
  <a href="https://github.com/kan3k1-ken/dual-mcu-companion/releases/download/v1.0.0/companion-console-v1-release.apk"><strong>Download Android APK</strong></a>
  · <a href="#connect-the-android-console">Connect the app</a>
  · <a href="#how-it-works">How it works</a>
  · <a href="#中文简介">中文简介</a>
  · <a href="https://github.com/kan3k1-ken/dual-mcu-companion/releases/tag/v1.0.0">v1.0.0 release</a>
</p>

Companion Core is a two-board desktop companion you can talk to, use from its touchscreen, or check from your phone. The touchscreen gives the companion a face; the Android console shows what's happening on the device.

| What you want to do | Where to start |
| :--- | :--- |
| Check the room or see what the device is sensing | Open **Home** in the Android app for temperature, humidity, distance, and tilt. |
| Check status without picking up your phone | Open **Status** or **Network** on the touchscreen. |
| Talk to the companion | Use Xiaozhi for Chinese voice interaction or the ESP-Claw integration for WeChat. |
| Give someone access to the console | Open **Admin** to create a member PIN and choose that member's permissions. |

## Android Console

<p align="center">
  <img src="media/android-console-home.png" width="380" alt="Signed-in Android Console home with a mood card, board connectivity, temperature and humidity gauges, ToF distance, and MPU6050 tilt">
  <br><sub>The signed-in Android home screen, captured in the emulator with sample readings.</sub>
</p>

**Home** groups the companion's mood, Wi-Fi and board connectivity, and sensor readings in one screen. The ToF sensor measures the distance to what's in front of the device, while the MPU6050 supplies pitch and roll. Temperature and humidity come from the device's environmental sensor.

**Admin** is the place to add or remove members, change individual permissions, and reset a member's PIN. Each member signs in with their own PIN.

## Touchscreen

<p align="center">
  <img src="media/lvgl-face.png" width="320" alt="Happy companion expression in the LVGL interface">
  <img src="media/lvgl-menu.png" width="320" alt="LVGL touchscreen menu with Games, Settings, and Status tiles">
  <br><sub>The companion's face and touch menu, captured in the LVGL simulator.</sub>
</p>

The companion's expression follows its local emotion state. Open the touch menu for **Status**, **Network**, **Settings**, or **Games**, where you can play Snake. These screens run directly on the STM32U5; the phone isn't needed to use the touchscreen.

## Voice and WeChat

**Xiaozhi** is the Chinese voice interface. The ESP32-S3 runs the audio and conversation connection. **ESP-Claw** provides a separate WeChat entry point. The Android console connects over LAN and uses its own device PIN sign-in.

## Connect the Android console

1. Install the [signed v1.0.0 APK](https://github.com/kan3k1-ken/dual-mcu-companion/releases/download/v1.0.0/companion-console-v1-release.apk).
2. Put the phone and Companion Core on the same local network. Open the app and enter the ESP32-S3's LAN address under **Device address**.
3. If you're setting up a new device, select **First use · Create administrator** and set a four-digit PIN. If an administrator is already configured, sign in with your assigned PIN.
4. Open **Home** for sensor readings or **Admin** to manage members and permissions.

If the app shows **Offline**, check the LAN address and confirm the phone and ESP32-S3 are on the same network. **Unknown** in a sensor card means the app has no reading to display, not that the sensor read zero.

## How it works

```text
Android Console  <-- LAN API -->  ESP32-S3  <-- UART -->  STM32U5
                                  |                      |
                                  Xiaozhi / ESP-Claw     LVGL / sensors / safety
```

| Component | Role |
| :--- | :--- |
| **STM32U5** | Drives the LVGL touchscreen, reads sensors, and owns safety decisions and local emotion state. |
| **ESP32-S3** | Runs Xiaozhi voice, ESP-Claw and WeChat, and the LAN API used by the phone. |
| **Android** | Connects to the S3 over the local network for sign-in, telemetry, and member management. |

The phone talks to the S3, not directly to the U5. For example, the U5 samples distance and tilt, the S3 receives the readings over the [shared UART protocol](contracts/uart_protocol.h), and the Android console reads the S3's LAN status. The U5 owns local safety decisions and drives the touchscreen independently of the app.

### LAN API at a glance

| Request | What the app uses it for |
| :--- | :--- |
| `POST /api/v1/session/pin` | Sign in with the device or member PIN. |
| `GET /api/v1/status` | Read board connectivity, ToF distance, and IMU state. |
| `GET /api/v1/environment` | Read temperature and humidity. |
| `GET /api/v1/members` | Load the member list for administrators. |

See the [Android LAN gateway](client/android/app/src/main/java/dev/companion/console/core/gateway/LanHttpGateway.kt) for request and response handling.

### Firmware updates

A signed paired OTA path coordinates updates to the STM32U5 and ESP32-S3. See the [U5 rollback verification](u5/docs/cota-paired-rollback-verification.md) and [S3 rollback verification](s3/docs/cota-paired-rollback-verification.md) for how the two firmware images are handled as a pair.

## Explore the source

| Area | Source |
| :--- | :--- |
| **STM32U5** | [LVGL UI](u5/ui/lvgl_ui.c), [sensor snapshot adapter](u5/bsp/u5_sensor_snapshot_adapter.c), [target entry point](u5/target/Core/Src/main.c) |
| **ESP32-S3** | [Xiaozhi connection](s3/target/xiaozhi_websocket_target.c), [ESP-Claw WeChat](s3/target/espclaw_wechat_target.c), [U5 link handling](s3/app/s3_u5_uart_multiplexer.c) |
| **Android** | [`client/android/`](client/android/) · Companion Console and [build instructions](client/android/README.md) |
| **Shared code** | [`contracts/`](contracts/) · inter-board protocol and schemas; [`host/`](host/) · host-side support |

[Third-party notices](THIRD-PARTY-NOTICES.md)

## 中文简介

Companion Core 是一个双板桌面伙伴。STM32U5 负责触摸屏、传感器和本地安全判断；ESP32-S3 负责小智中文语音、ESP-Claw 微信接入和局域网服务，两块板通过 UART 通信。

在触摸屏上可以看表情、查设备状态、进设置或玩贪吃蛇。手机连到同一局域网后，用设备 PIN 登录即可查看温湿度、距离和姿态；管理员可以为不同成员单独设置权限。可从 [v1.0.0 发布页](https://github.com/kan3k1-ken/dual-mcu-companion/releases/tag/v1.0.0) 下载 Android 安装包。
