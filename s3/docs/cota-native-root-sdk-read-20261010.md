# Native Secure Boot root read correction

Task: `s3-cota-native-root-sdk-read-20261010` (desktop source closeout only).

The installed SDK returns eFuse register pointers, not RAM byte arrays.
Replace diagnostic byte dereferences and authorizer MMIO comparisons with
purpose-scoped `esp_efuse_read_block` copies into RAM. Check actual block
bounds/purpose/read-protection/revocation before and after reading and reject
zero/erased roots. Both startup and live authorization fail closed.

Native root remains
`743cdf8363e0c7ce8c826d6ecc36d0760b588521544343b4a774235871aa2c70`;
the outer COTA signing root is distinct. No security settings, roots,
partitions, eFuse writes, NVS mutation or tasks are changed.

Public host suite passes 118/118. Focused root-read/provider negative cases
use non-dereferenceable MMIO-like pointers and a slot0-to-KEY2 fixture.
Changed-file quality passes with existing full-tree analyzer deviations
retained. Native USB-only counter2 clean WIP build and independent linked SDK
symbol/hash inspection pass. Static RAM is 151,556 B; additional owned nested
frames are 256 B. Resource contract returns nonblocking UNKNOWN because its
baseline threshold is unset; full physical SDK stack peak/timing is unmeasured.

Evidence is in the integration workspace at
`artifacts/s3/cota-native-root-sdk-read-20261010/review.md` and
`desktop-evidence.json`. WIP commit
`1d8973080ff64daac8d3c3a6a470ebcf3544a24b` and its build are diagnostic-only,
never hardware acceptance artifacts. Rebuild/sign exact clean verified
closeout HEAD before a separately reviewed app-only HIL task.

No board operation was performed. Corrected physical digest/read protection,
runtime stack/timing, protected admission and actual paired OTA success/
restart/rollback/client acceptance are not proven by this desktop closeout.
