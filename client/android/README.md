# Companion Console

Android console for Companion Core. Connect to the S3 LAN address and sign in with a device PIN to view live sensor readings. Administrators can manage members and per-member permissions.

Build with JDK 17 and Android SDK Platform 37. Set `ANDROID_HOME`, then run `./gradlew :app:testDebugUnitTest :app:assembleDebug` (on Windows, use `gradlew.bat`). The project uses the real LAN gateway by default.
