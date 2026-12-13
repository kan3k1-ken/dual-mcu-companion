# S3 COTA Release Counter Verification

Task: `s3-cota-release-counter-20261003`

The release build tooling accepts an explicit positive COTA image counter. The
release profile defaults to 1; a non-default counter is rejected by development
profiles. This task verifies counter 2 as a desktop release-build input only.

Desktop gates completed on clean S3 commit
`51b93b99ba21170d06177cbeac2ce1eb51947b57`:

- PowerShell parsing and `git diff --check`: passed.
- Release-profile contract: passed for default 1, explicit 2, invalid values,
  and rejection of non-default development counters.
- S3 quality: passed with the pre-existing full-baseline cppcheck deviation
  recorded; changed-file format and cppcheck checks passed.
- S3 host tests: 118/118 passed.
- Isolated development build: passed; RAM 150080/8388608 bytes, Flash
  5027239/5242880 bytes.

Verified desktop checkpoint: `f7126599a9b1feb2080830d3db03e27b03fc84e0`.

The isolated release build passed with counter 2. The application descriptor
has magic `0xABCD5432`, secure version 2, and app version `f712659`. esptool
reported a valid checksum and validation hash for the 5,046,272-byte BIN
(SHA-256 `e30a3dab8d29a9dd4ac08a96ee7e528b7cba161e4f2401122cd888eb9c7a6fa2`).
The 5 MiB `ota_0` slot has 192,512 bytes of conservative headroom after a
4 KiB signature allowance. Both filesystem images match their partition sizes.

Static RAM use is 150,168 bytes. The resource verdict remains `UNKNOWN`,
non-blocking, because no RAM threshold is configured; runtime stack and
scheduler metrics were not measured. The consolidated task review found no
new in-scope blocking finding. Detailed evidence is under
`artifacts/s3/cota-release-counter-20261003/`.

No signing, provisioning, flash, reset, debug, or device operation is part of
this task. The unsigned counter-2 image is diagnostic-only and must not be
flashed. Protected Trust, Admission, and floor state remain unresolved, so
this task does not claim product or paired-OTA acceptance.
