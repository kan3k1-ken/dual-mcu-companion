# U5 USB OTA qualification

Task: u5-cota-usb-qualification-20261007.

Default production firmware uses CHU1 schema 1/mask ff. The explicit
`Invoke-OtaAppBuild.ps1 -UsbBoardOnly` build uses schema 2/mask e7 and
preserves all battery/motion source and full-product protection.

USB observations require initialized, unauthorized, inactive motion and an
initialized output-disable owner with no enable/fault. POWER/MOTION healthy
bits remain zero. Install, confirmation and paired rollback use the compiled
USB permission; signatures, hashes, admission, binding, fresh session and
peripheral baseline remain required.

Desktop validation passed: public U5 quality-r2; full/USB policy matrix
(health/authorizer/target/rollback); default motion/output 2/2; default
power/fault/sensor 4/4; installer 650 callback and 28 native revocation
boundaries; normal and USB installer-enabled Release builds; diff check and
bounded review. Evidence: artifacts/u5/cota-usb-qualification-20261007.

This is a verified desktop checkpoint, not hardware acceptance. Fresh clean
build identity, runtime timing, deployment and paired/client OTA acceptance
remain to be established. Only battery and motion-base physical tests are
deferred; their software is retained and tested.
