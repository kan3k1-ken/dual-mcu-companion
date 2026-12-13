# S3 USB dual-board OTA qualification

Task: `s3-cota-usb-qualification-20261007`.

`COMPANION_COTA_USB_BOARD_ONLY` defaults OFF. The public isolated release
builder selects it only with `-UsbBoardOnly`. Both boards must use the same
scope: full requires CHU1 schema 1 and mask `0xff`; USB requires schema 2 and
mask `0xe7`. A mismatched schema/mask or excluded healthy claim is rejected.

USB write permission requires every retained health bit plus the existing
fresh, current-session HEALTH/SNAPSHOT identity and phase proof. The U5
producer additionally requires initialized, unauthorized, inactive movement
and successful output inhibition. Physical power/motion facts stay false;
legacy target coordinator fields carry operation permission for the selected
compiled scope. Native security, deployment binding, durable decisions,
antirollback and client admission still apply.

Battery/motion source and full-scope protections are retained. Their absent
physical tests are deferred, never counted as passes. USB qualification does
not establish battery behavior, actuator behavior or production acceptance.

Desktop validation uses the public S3 quality runner, strict C11 tests for
both scopes (health owner, pair finalization, rollback, SDK safety, trial),
actual configuration full/USB/full generation and native artifact inspection.
The full/USB matrix passed all ten affected runner combinations, including
actual configuration restoration and opposite-scope rejection. Public
changed-file quality and the bounded source review passed, with the existing
baseline analysis deviations recorded. Normal and USB native counter-2 builds
both passed SDK/artifact inspection and signed slot fit. USB static RAM is
151548 bytes; its signed application occupies 4984832 of 5242880 bytes. The
signed bootloader occupies the exact 32768-byte allocation.

A verified desktop checkpoint may now be recorded. Acceptance artifacts must
be rebuilt from that exact clean checkpoint and independently signed. Native
commissioning, deployed runtime resources and actual paired OTA remain open;
desktop checks do not establish those results. Earlier WIP artifacts remain
ineligible for flashing or acceptance.
