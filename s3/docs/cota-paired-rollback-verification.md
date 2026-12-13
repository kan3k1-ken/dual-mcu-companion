# Ordered paired rollback

Task: `s3-cota-paired-rollback-20261003`.

The existing durable coordinator enters ROLLBACK before either reset. The S3
target proves exact running unconfirmed candidate, exact native-valid source
slot, unchanged protected floor and SDK rollback eligibility. An independently
matched U5 candidate SNAPSHOT and HEALTH provide current-session power, motion
and link facts; unhealthy trial peripherals need not prevent recovery.
Independent release/security/physical predicates remain mandatory.

Operation 12 retains the exact CIR1 candidate/admission binding. The session
owner alone retries identical wire bytes. UNAVAILABLE/BUSY/POWER/SAFETY can be
retried after one second with a fresh sequence; other errors latch restricted
recovery. An ACK is not source boot. RESET_PENDING requires a different
session before source proof; SOURCE_RUNNING requires later SNAPSHOT and HEALTH
sequences. Both proofs retain their two-second local observation lifetime.
Reconnection discards observations, never the rollback identity or barrier.

Source is probed first. A well-formed nonmatching snapshot can select a fresh
candidate probe after three seconds, without relabeling cached observations.
After verified reset intent, the target returns to source probing and uses a
bounded session reconciliation deadline. Only exact fresh source U5 permits
one local SDK rollback attempt. Returned reset/rollback is not repeated in the
same boot. Final REVERTED also requires exact native-valid local source and
fresh healthy source pair, power and safety. Any durable DECIDE or actual
confirmation closes automatic rollback.

Final strict C11 actual-source evidence: op12/transport/peer-proof 533 checks,
trial selector/extracted target callbacks 339 checks, local health 209 and
protected NVS 50 plus disabled-development NVS 2 checks, all PASS. Full S3 Host
118/118 and public quality PASS with the established recorded baseline deviation.
Review findings are fixed: local rollback requires full healthy exact source U5;
running candidate requires actual PENDING_VERIFY, not merely a selected NEW slot.

Exact clean WIP `06793c50656f04b3a0f29b508a8f2be2c9d62cf3` isolated target build
PASS in 691.81 seconds, with parent source and frozen inputs unchanged. RAM:
151464 bytes; Flash: 5038195/5242880 bytes; BIN: 5038592 bytes, headroom 204288.
Artifact identities and hashes are in
`artifacts/s3/cota-paired-rollback-20261003/reviewed-build-evidence.json`.
Resource verdict UNKNOWN/nonblocking for the existing baseline desktop contract:
thresholds are unset and physical stack/scheduling are not measured. Review:
APPROVE_DESKTOP_CLOSEOUT_WITH_RECORDED_LIMITATIONS.

The compiled WIP images remain diagnostic-only and must not be flashed, signed
or used for HIL. This desktop increment creates a verified source checkpoint
and documentation-only closeout, not a current release artifact. The next
release/HIL task must build from its exact clean verified checkpoint/closeout.

Verified desktop checkpoint:
`a7c3a9fb20c1a7b1dddac02f0618e0cfc8d4a9a1`. Its firmware and tests match the
reviewed `06793c5` build; only this verification record changed. The checkpoint
and subsequent record-only closeout do not relabel that WIP binary as a release
artifact. All task-owned source and index changes were clean after checkpoint.

No new task, dynamic allocation, ISR callback, pin change, privacy release,
signing, flash or hardware claim is introduced. Physical stack/SDK validation
latency, UART/watchdog scheduling, actual deployment protection and independent
physical facts remain product prerequisites. Desktop tests use SDK/native-image
and protected-journal boundary doubles; they are not paired OTA HIL.
