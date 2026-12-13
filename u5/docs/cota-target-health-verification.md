# U5 OTA candidate target-health verification

Task: `u5-cota-target-health-diagnosis-20261004`.
Accepted firmware checkpoint: `1a6cc08ea769b29ba658102aea952cb548889b55`.
Candidate: MCUboot `1.0.15+0`, security counter25.

The fixed RGB565 backdrop preserves all23 accepted screenshots and42
animation/traffic steps. Public quality, full73/73 Host tests,3000 guarded
reference cases, clean normal623/623 and Primary Release643/643 builds,
exact provenance and static/scheduler resource checks passed. Primary
RAM286056/ROM483744B; backdrop32472B read-only ROM and no runtime buffer.
Deadline10ms, DMA ownership, cadence, priorities, pins, clocks and OTA/safety
rules are unchanged.

Once-signed candidate SHA256:
`d54906ccbb581efe36572bb525bf6cf1c811255e6428a9ca101ee79877549c80`.
Unsigned payload SHA256:
`ed0ab45bcbad00a3fe87fccf3401aa10868547fc78d8569784b076063974ed3e`.
Primary ELF SHA256:
`783169df78b3ec7cb81e8f5904a184c98ac6d5f76dd89a727821fa0329ce00c8`.

On-target Secondary-only stage/verify/swap passed;65raw/63scheduler-ready
records covered62000ms. Runtime and UI deadline increments were both0,
with free stacks5668/5804/5676B and no runtime/UI fault, watchdog starvation
or extra reset. Startup cumulative misses remain visible. Same-manifest
reset-only rollback restored Factory1.0.1+0/counter20 across62048ms.
Factory's existing deadline increments24/24 remain recorded. Both operations
released the hardware coordinator safely; normal/Primary ELF hashes were
preserved. The board is left on Factory after this bounded verification.

Evidence in the integration workspace:

- `artifacts/u5/cota-current-ota-hil-20261004/v115-runtime-independent.json`
- `artifacts/u5/cota-current-ota-hil-20261004/v115-rollback-independent.json`
- `artifacts/u5/cota-current-ota-hil-20261004/v115-hil-review.md`
- `artifacts/u5/cota-target-health-diagnosis-20261004/primary-release-clean-v115-build-evidence.json`
- `artifacts/u5/cota-target-health-diagnosis-20261004/primary-release-v115-scheduler-report.json`
- `artifacts/u5/cota-target-health-diagnosis-20261004/target-closeout-review.md`

This record-only closeout does not change the accepted firmware or assert
that a later Git HEAD was flashed. S3 native deployment/Trust/Admission,
paired joint confirmation/interruption/ordered rollback and phone acceptance
remain open. Battery, servo and actuators are disconnected; their physical
acceptance is neither demonstrated nor waived. Earlier failed candidate and
process diagnostics remain part of the evidence.
