# Native USB startup recovery

Task: `s3-cota-usb-commission-20261007`.

The signed USB native image at `8ba148f` passed Secure Boot and enabled release
Flash Encryption, but aborted before `app_main` while reserving 98304 bytes of
internal/DMA RAM. Explicit native release configuration now selects the pinned
SDK default of 32768 bytes. The protected pool, PSRAM and native protections
remain enabled; ordinary board defaults and peripheral code are unchanged.

PowerShell syntax, native configuration/refusal tests, affected quality and the
full native desktop build passed at diagnostic checkpoint-wip `99e8446`.
The actual SDK input, application header and generated JSON agree on the
reservation. Static RAM is 151556 bytes; the signed application occupies
4984832 of 5242880 bytes. Baseline analysis deviations remain recorded.

The subsequent `checkpoint` records those desktop gates. Only a new clean
build from that checkpoint may be signed and used for hardware recovery;
the checkpoint-wip output is diagnostic-only.

This board already reports native security flags 1781 and encryption count 7.
Recovery requires existing MAC-bound FE custody and distinct address-bound
ciphertexts for the application slots at `0x410000` and `0x910000`. ROM writes,
safe transport cleanup, sustained exact-image runtime and memory headroom are
separate evidence. Native root readback, Trust/Admission and paired upgrade,
confirmation, interruption and rollback acceptance remain open. Battery and
motion hardware acceptance is deferred with code and protections retained.
