# U5 paired rollback endpoint

Task: u5-cota-paired-rollback-20261003. Starting clean closeout: dfade46.

Implements CIR1/CRR1 operation 12 with actual protected admission and independently
matched current-session peer SNAPSHOT evidence. Existing bounded trial-journal
recovery is independent of installer faults. The actual install-enabled target
measures Secondary incrementally and requires its full signed-image hash and
counter to equal the protected previously confirmed source. REVERT, unconfirmed
Primary, unchanged floor, power/safety and independent binding are rechecked
before a UART-drained one-shot reset. STATUS and transport replay never reset.
Rollback restricts further installation and confirmation in the current boot.

WIP rollback anchor: ba90d5eba0f4f00376a1047fb59706131c9c99d6, seventeen
declared paths. Diagnostic-only; never use its artifacts for flash or HIL.
The final increment also rechecks RX generation after authority evaluation,
names internal success zero explicitly, repairs the confirmation guard order,
and verifies shared target provenance and per-runtime recovery cadence.

Final focused and full Host (73/73 plus lane COTA scripts), public quality,
normal and install-enabled Primary builds pass. Scoped target/owner cppcheck
and generated USER CODE preservation pass. Consolidated desktop review approves
with explicit physical limitations. Static normal and Primary gates PASS at
verified clean checkpoint 02486787f2eb0d06193907e683aaa3c2f8b350cb. Final Primary
RAM 281424 B and ROM 715472/851456 B, leaving 135984 B. Prior images are preserved.
No signing or hardware operation.

Evidence root: artifacts/u5/cota-paired-rollback-20261003/.

Product limitations remain explicit: direct-development independent release and
physical binding is absent; protected deployment, physical timing/stack and final
ordered S3/U5 rollback, confirmation and interruption HIL remain unverified.
