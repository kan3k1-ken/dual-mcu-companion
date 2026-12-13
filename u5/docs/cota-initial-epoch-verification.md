# U5 initial protected trust epoch

Task: u5-cota-initial-epoch-20261002.
Verified desktop checkpoint: 3b110eb89335a671ec9ab7c9baf57c5cfd07772b.

Initial epoch 0 and rotated epochs are admitted only against the exact validated
protected trust hash/epoch. ADMIT, SNAPSHOT, CJD1 readback and candidate restart
regressions passed, including missing-trust/mismatch/fault rejection. All ten
admission-target groups run twice and correctly return exit 1 on failure.

Evidence is under artifacts/u5/cota-initial-epoch-20261002 in the integration
workspace: quality.log, build.log, ota-build.log, host-tests.log (73/73 plus COTA
groups), reproduction.md and review.md. Dirty-tree build outputs are diagnostic
desktop evidence, not releasable or flashable artifacts.

No target was changed. Deployment-policy/fact binding, protected provisioning,
new matched signed images and paired OTA trial/confirmation/rollback remain open.
