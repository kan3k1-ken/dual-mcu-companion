# Actuator cutoff result verification

Task: `u5-servo-cutoff-result-20261003`.

The actual bridge previously returned successful stop when its bound OE-disable
callback failed. The adapter and bridge abort APIs now return that result;
bridge stop counts failure and the existing actuator task records
`output_inhibit_failed`, increments sink failures and returns false. The two
quadruped caller branches for motion anomaly and inhibited cleanup also return
failure and increment cycle failures when their abort callback fails. Software
inhibition/fault latches persist regardless of callback success, so restored
power or link cannot reenable output. Legacy adapters without an OE callback
retain software-only inhibition; that result never proves electrical cutoff.

The focused regression binds the actual actuator task, scheduler, adapter,
calibration and safety code to counted bus/OE callbacks. Eight task/runtime
power/link-loss, motion-anomaly, inhibited-cleanup and successful/failed-cutoff
scenarios check result, failure metrics,
no new frame and no automatic reenable. The old implementation fails the
callback-refusal scenario; the repaired implementation passes. Seven public
dependent Host targets, final public quality and normal/Primary builds passed.
Consolidated caller review passed with physical limitations. Verified desktop
checkpoint `af3f6fe4fa8ddac55dcceee1671f8bdbb3cd819a` records these gates.
Both public build wrappers revalidated that exact clean checkpoint; artifact,
map, config and source hashes are retained in build-evidence.json. Earlier
WIP artifacts remain diagnostic-only. The final closeout is record-only;
no hardware, deployment, signing or paired acceptance is implied.

Evidence: `artifacts/u5/servo-cutoff-result-20261003/` and the integration
`power-effect-actuator-before-fix-20261003.log`. Fixture calibration, power,
bus and OE callbacks are desktop inputs, not physical hardware acceptance.
Battery/load/current/thermal, measured OE/PWM cutoff, mechanics, power-cut
recovery and actual paired OTA remain open. No device operation or signing.
