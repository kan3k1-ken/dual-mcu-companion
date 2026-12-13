"""Fixed U5 Secondary test-swap diagnostics under canonical HIL coordination.

An initial boot/reset is intentional. A subsequent read must resume the core,
never reset it: resetting an unconfirmed MCUboot candidate can revert it.
"""

import argparse
import hashlib
import json
import os
import shutil
from pathlib import Path
import re
import struct
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
TASK_ID = "u5-v1-current-ota-hil-20261004"
CONFIG_SHA = "f2a72f952598960ca5e2f9450d438237e0fdf23bdd59a4f08f0851d9d5900fda"
PROBE_ID = "001F00333234511037333934"
CLI = Path(os.environ["STM32_CUBE_CLT_ROOT"]) / "STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe" if os.environ.get("STM32_CUBE_CLT_ROOT") else Path(shutil.which("STM32_Programmer_CLI") or "STM32_Programmer_CLI")
HARDWARE_ROOT = ROOT / "artifacts/u5/hardware"
PRIMARY = "0x08020000"
SECONDARY = "0x080F0000"
SLOT_BYTES = 832 * 1024
HEADER_BYTES = 32
TRAILER_MAGIC = bytes.fromhex("10002de15d29410b8d77679c110f1f8a")
PUBLIC_PIN = "9d73bf0dd586ee848052810829d2d9a0383260b04df7c58b06525ebfb86800a7"
CONNECTION = ("-q", "-c", "port=SWD", "mode=HOTPLUG", "freq=1000", f"sn={PROBE_ID}")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_json(path):
    return json.loads(path.read_text("utf-8-sig"))


def bounded_path(value, parent):
    path = (ROOT / value).resolve()
    require(path.is_relative_to(parent.resolve()) and path.is_file(), "Artifact outside declared root or missing")
    return path


def validate_authority(task, governance, manifest, head, subject, dirty):
    require(task.get("taskId") == TASK_ID and task.get("profile") == "u5-firmware" and
            task.get("status") == "in-progress", "Exact active U5 task required")
    require(governance.get("task") == f"tasks/{TASK_ID}.json", "U5 lane governance mismatch")
    permissions = task.get("permissions", {})
    require(all(permissions.get(key) is True for key in ("cli", "hardware", "flash", "reset", "serialRead")),
            "Fixed swap/reset/serial authority missing")
    require(all(permissions.get(key) is False for key in
                ("serialWrite", "debug", "optionByte", "eFuse", "signing", "remote")),
            "Unexpected mutable or raw debugger authority")
    require(not dirty and "checkpoint-wip" not in subject.lower() and
            re.search(r"\b(?:checkpoint|closeout)\b", subject.lower()),
            "HIL requires a clean verified checkpoint/closeout, never checkpoint-wip")
    require(task.get("sourceBinding", {}).get("verifiedCheckpoint") == head,
            "Task verified checkpoint does not match clean HEAD")
    require(all(task.get("gateStatus", {}).get(key, "").startswith("passed") for key in
                ("quality", "build", "host", "review")), "Desktop HIL gates incomplete")
    require(manifest.get("kind") == "u5-ota-hil-image-v1" and
            all(manifest.get(key) == head for key in
                ("commit", "runnerCommit", "sourceFirmwareCommit", "imageBuildCommit")),
            "Runner, firmware and artifact build must match the exact current HEAD")
    upgrade = manifest.get("signedUpgrade", {})
    require(upgrade.get("slotAddress") == SECONDARY and upgrade.get("bytes") == SLOT_BYTES and
            HEADER_BYTES < upgrade.get("signedImageBytes", 0) < SLOT_BYTES - 48,
            "Only the exact full Secondary slot is permitted")
    for version in (manifest.get("version", ""), upgrade.get("version", "")):
        require(re.fullmatch(r"\d+\.\d+\.\d+\+\d+", version), "Invalid image version")
    require(upgrade["version"] != manifest["version"] and
            upgrade.get("securityCounter", 0) > manifest.get("securityCounter", 0),
            "Candidate must be distinct and above the Factory counter")


def pending_image(source, signed_bytes):
    require(len(source) == SLOT_BYTES and all(byte == 0xff for byte in source[signed_bytes:]),
            "Full Secondary slot requires erased padding/trailer")
    pending = bytearray(source)
    pending[-48] = 0x02
    pending[-16:] = TRAILER_MAGIC
    return bytes(pending)


def command(action, path=None):
    if action == "stage":
        return ["-q", "-c", "port=SWD", "mode=UR", "reset=HWrst", "freq=1000", f"sn={PROBE_ID}",
                "-d", str(path), SECONDARY, "-v", "-rst"]
    if action == "reset":
        return [*CONNECTION, "-rst"]
    if action == "read-resume":
        return [*CONNECTION, "-u", PRIMARY, str(HEADER_BYTES), str(path), "-run"]
    if action == "resume":
        return [*CONNECTION, "-run"]
    raise ValueError("Unknown fixed U5 operation")


def header_matches(data, version):
    if len(data) != HEADER_BYTES:
        return False
    expected = tuple(map(int, re.fullmatch(r"(\d+)\.(\d+)\.(\d+)\+(\d+)", version).groups()))
    return (struct.unpack_from("<I", data)[0] == 0x96F3B83D and
            struct.unpack_from("<H", data, 8)[0] == 0x200 and
            struct.unpack_from("<BBHI", data, 20) == expected)


def runtime_summary(path):
    records = [json.loads(line) for line in path.read_text("utf-8-sig").splitlines() if line.strip()]
    require(len(records) >= 35 and all(record.get("event") == "u5_runtime" for record in records),
            "Insufficient candidate runtime records")
    ticks = [record["ts_ms"] for record in records]
    require(all(type(tick) is int and tick >= 0 for tick in ticks) and
            all(right >= left for left, right in zip(ticks, ticks[1:])),
            "Runtime reset/discontinuity or invalid timestamp")
    for field in ("runtime_fault", "ui_fault", "watchdog_starvations"):
        require(all(record.get(field) == 0 for record in records), f"Runtime failure: {field}")
    first_ready = next((index for index, record in enumerate(records)
                        if record.get("scheduler_ready") == 1), len(records))
    startup = records[:first_ready]
    require(len(startup) <= 2 and all(record.get("scheduler_ready") == 0 and record["ts_ms"] == 0
                                    for record in startup), "Unexpected startup records")
    ready = records[first_ready:]
    require(len(ready) >= 35 and all(record.get("scheduler_ready") == 1 for record in ready) and
            ready[-1]["ts_ms"] - ready[0]["ts_ms"] >= 30000,
            "Insufficient continuous scheduler-ready observation")
    return {"records": len(ready), "rawRecords": len(records), "startupRecords": len(startup),
            "spanMs": ready[-1]["ts_ms"] - ready[0]["ts_ms"], "sha256": sha(path.read_bytes()),
            "runtimeFaults": 0, "uiFaults": 0, "watchdogStarvations": 0,
            "runtimeDeadlineMissDelta": ready[-1].get("runtime_deadline_misses", 0) -
                ready[0].get("runtime_deadline_misses", 0),
            "uiDeadlineMissDelta": ready[-1].get("ui_deadline_misses", 0) -
                ready[0].get("ui_deadline_misses", 0),
            "movementFaultsObserved": sorted({record.get("movement_fault") for record in records}),
            "physicalPowerOrActuatorAcceptance": False}


def perform(operation, manifest, directory, execute, capture, wait=time.sleep, now=time.monotonic):
    """Testable real command sequence; no mutable command after the initial reset."""
    require(operation in ("StageAndBoot", "ObserveStagedCandidate", "ResetForRevert"),
            "Unknown target operation")
    expected = manifest["version"] if operation == "ResetForRevert" else manifest["signedUpgrade"]["version"]
    initial_version = manifest["version"] if operation == "StageAndBoot" else manifest["signedUpgrade"]["version"]
    initial_header = directory / "primary-initial.bin"
    code, _ = execute("read-initial", command("read-resume", initial_header))
    require(code == 0 and initial_header.is_file() and header_matches(initial_header.read_bytes(), initial_version),
            "Initial Primary identity mismatch; no stage/reset allowed")
    if operation == "StageAndBoot":
        code, output = execute("stage", command("stage", directory / "secondary-pending.bin"))
        require(code == 0 and "Download verified successfully" in output, "Secondary write/verify failed")
    elif operation == "ResetForRevert":
        code, _ = execute("reset", command("reset"))
        require(code == 0, "Rollback reset failed")
    deadline = now() + 120
    attempt = 0
    while True:
        wait(2)
        header = directory / f"primary-before-{attempt:03d}.bin"
        code, _ = execute(f"read-before-{attempt:03d}", command("read-resume", header))
        require(code == 0 and header.is_file() and header.stat().st_size == HEADER_BYTES,
                "Primary polling read/resume failed; no automatic retry")
        if header_matches(header.read_bytes(), expected):
            before = sha(header.read_bytes())
            break
        require(now() < deadline, "Expected Primary image did not appear within 120 seconds")
        attempt += 1
    runtime = directory / "runtime.jsonl"
    capture(runtime)
    summary = runtime_summary(runtime)
    after = directory / "primary-after.bin"
    code, _ = execute("read-after", command("read-resume", after))
    require(code == 0 and after.is_file() and header_matches(after.read_bytes(), expected) and
            sha(after.read_bytes()) == before, "Primary identity changed across runtime capture")
    return {"version": expected, "primaryHeaderSha256": before, "runtime": summary,
            "intentionalResetCount": 0 if operation == "ObserveStagedCandidate" else 1,
            "postHeaderResetCount": 0,
            "readCleanup": "resume-core-without-reset", "pairedOtaAcceptance": False}


def validate_capture_failure(task, manifest, source, pending):
    """Bind a reviewed capture-only incident; never accept its failed operation."""
    binding = manifest.get("captureFailureStage", {})
    require(binding and binding == task.get("captureFailureStage"), "Unreviewed capture incident")
    stage_id = binding.get("runId", "")
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", stage_id), "Invalid prior stage identity")
    directory = HARDWARE_ROOT / f"u5-ota-swap-{stage_id}"
    stage_path = bounded_path(directory / "evidence.json", HARDWARE_ROOT)
    require(sha(stage_path.read_bytes()) == binding.get("evidenceSha256"), "Prior stage evidence changed")
    stage = read_json(stage_path)
    require(stage.get("taskId") == TASK_ID and stage.get("runId") == stage_id and
            stage.get("operation") == "StageAndBoot" and stage.get("head") == binding.get("head") and
            stage.get("manifestSha256") == binding.get("manifestSha256") and
            stage.get("sourceSha256") == sha(source) and stage.get("configSha256") == CONFIG_SHA and
            stage.get("probeId") == PROBE_ID and stage.get("failure") == "Passive COM24 runtime capture failed" and
            stage.get("accepted") is False and stage.get("operationVerified") is False and
            stage.get("officialSignatureVerification", {}).get("exitCode") == 0,
            "Prior stage is not the reviewed verified-write/capture-only failure")
    commands = stage.get("commands", [])
    require(len(commands) >= 3 and commands[0].get("name") == "read-initial" and
            commands[1].get("name") == "stage", "Prior stage command ordering changed")
    for entry in commands:
        name = entry.get("name", "")
        expected = command("stage", directory / "secondary-pending.bin") if name == "stage" else \
            command("read-resume", directory / ("primary-initial.bin" if name == "read-initial" else
                                               "primary-" + name.removeprefix("read-") + ".bin"))
        log = bounded_path(directory / f"{name}.log", HARDWARE_ROOT)
        require(entry.get("exitCode") == 0 and entry.get("arguments") == expected and
                sha(log.read_bytes()) == entry.get("outputSha256"), "Prior stage command/log changed")
    require(sum(entry.get("name") == "stage" for entry in commands) == 1 and
            all(re.fullmatch(r"read-before-\d{3}", entry.get("name", "")) for entry in commands[2:]) and
            b"Download verified successfully" in (directory / "stage.log").read_bytes() and
            (directory / "secondary-pending.bin").read_bytes() == pending,
            "Prior write/verify/pending image is not exact")
    candidate = bounded_path(directory / binding.get("candidateHeader", ""), HARDWARE_ROOT)
    require(candidate.parent == directory and sha(candidate.read_bytes()) == binding.get("candidateHeaderSha256") and
            header_matches(candidate.read_bytes(), manifest["signedUpgrade"]["version"]),
            "Prior candidate identity changed")
    return {"runId": stage_id, "head": stage["head"], "evidenceSha256": binding["evidenceSha256"],
            "candidateHeaderSha256": binding["candidateHeaderSha256"], "priorAccepted": False}


def recover_capture_incident(task, coordinator):
    """Explicit coordinator-only recovery; no target command or failed-action retry."""
    require(task.get("permissions", {}).get("captureFailureRecovery") is True and
            task.get("userConfirmedUsbOnlyBatteryAndActuatorsDisconnected") is True,
            "Reviewed recovery/isolation authority missing")
    incident = task.get("captureFailureStage", {}).get("quarantineId", "")
    require(re.fullmatch(r"[0-9a-f]{32}", incident), "Exact reviewed quarantine ID required")
    before = coordinator.status()
    require(before["ok"] and before["blocked"] and not before["owner_active"] and
            before["quarantine_id"] == incident, "Quarantine incident changed or is still owned")
    recovered = coordinator.recover(safe_state_confirmed=True, quarantine_id=incident, accept_config_change=False)
    require(recovered.get("ok") and recovered.get("recovered_quarantine_id") == incident and
            not recovered.get("resumed") and not recovered.get("config_change_accepted"),
            "Exact capture-only quarantine recovery failed")
    after = coordinator.status()
    require(after["ok"] and not after["blocked"] and not after["owner_active"] and
            after["quarantine_id"] is None, "Recovered hardware is not safely unowned")
    return {"leaseBefore": before, "recovery": recovered, "leaseAfter": after,
            "safeRelease": True, "recoveryComplete": True, "accepted": False,
            "intentionalResetCount": 0, "claim": "reviewed-capture-incident-recovery-only-no-target-operation"}


def run_process(arguments, timeout, environment=None):
    result = subprocess.run(arguments, cwd=ROOT, env=environment, capture_output=True,
                            timeout=timeout, creationflags=0x08000000)
    return result.returncode, result.stdout + result.stderr


def finalize(lease, evidence, directory, coordinator, complete):
    """Never persist accepted=True before safe release and its status check pass."""
    evidence.update({"operationVerified": complete, "accepted": False, "safeRelease": False})
    target = directory / "evidence.json"
    try:
        target.write_text(json.dumps(evidence, indent=2) + "\n", "utf-8")
    except Exception:
        lease.release(safe_state_confirmed=False, processes_reaped=True, audit_ok=False)
        raise
    released = lease.release(safe_state_confirmed=complete, processes_reaped=True, audit_ok=True)
    if not complete:
        require(not released, "Failed operation unexpectedly released hardware without quarantine")
        return
    require(released, "Verified operation could not safely release hardware")
    state = coordinator.status()
    require(state["ok"] and not state["blocked"] and not state["owner_active"] and
            state["quarantine_id"] is None, "Hardware state after release is not safe")
    evidence.update({"accepted": True, "safeRelease": True, "leaseAfter": state})
    target.write_text(json.dumps(evidence, indent=2) + "\n", "utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--preflight-only", action="store_true")
    mode.add_argument("--allow-hardware", action="store_true")
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--operation", choices=("StageAndBoot", "ObserveStagedCandidate",
                        "RecoverCaptureQuarantine", "ResetForRevert"), required=True)
    parser.add_argument("--run-id", required=True)
    args = parser.parse_args()
    require(os.environ.get("EMBEDDED_TASK_ID") == TASK_ID and
            re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", args.run_id), "Exact task/run identity required")
    lane = ROOT / ".codex/workspaces/u5"
    task = read_json(lane / f"tasks/{TASK_ID}.json")
    manifest_path = bounded_path(args.manifest, HARDWARE_ROOT)
    manifest = read_json(manifest_path)
    head = subprocess.check_output(["git", "-C", str(ROOT / "u5"), "rev-parse", "HEAD"], text=True).strip()
    dirty = subprocess.check_output(["git", "-C", str(ROOT / "u5"), "status", "--porcelain"], text=True).strip()
    subject = subprocess.check_output(["git", "-C", str(ROOT / "u5"), "show", "-s", "--format=%s", "HEAD"],
                                      text=True).strip()
    validate_authority(task, read_json(lane / "governance.json"), manifest, head, subject, dirty)
    require(sha(Path(os.environ["AGENTIC_HIL_CONFIG"]).read_bytes()) == CONFIG_SHA, "Canonical config changed")
    require(CLI.is_file(), "Declared programmer unavailable")
    source_path = bounded_path(manifest["signedUpgrade"]["path"], HARDWARE_ROOT)
    source = source_path.read_bytes()
    signed_bytes = manifest["signedUpgrade"]["signedImageBytes"]
    require(sha(source) == manifest["signedUpgrade"]["sha256"] and
            sha(source[:signed_bytes]) == manifest["signedUpgrade"]["signedImageSha256"],
            "Signed Secondary hash mismatch")
    require(header_matches(source[:HEADER_BYTES], manifest["signedUpgrade"]["version"]),
            "Source signed header does not match candidate version")
    pending = pending_image(source, signed_bytes)
    build = read_json(bounded_path(manifest["imageBuildEvidence"], ROOT / "artifacts/u5"))
    require(build.get("commit") == head and build.get("unsignedSha256") ==
            sha(source[0x200:0x200 + struct.unpack_from("<I", source, 12)[0]]),
            "Current-HEAD Primary build evidence or payload identity mismatch")
    public_root = ROOT / "artifacts/integration/cota-local-release-signer-20260930/public-roots"
    require(manifest.get("publicPin") == PUBLIC_PIN and sha((public_root / "u5-public.der").read_bytes()) ==
            PUBLIC_PIN, "Approved release public root mismatch")
    verification_environment = dict(os.environ)
    verification_environment["PYTHONPATH"] = str(ROOT / "u5/target/artifacts/mcuboot-python")
    verify_code, verify_output = run_process([sys.executable, "-B",
        str(ROOT / "u5/third_party/mcuboot-2.4.0/scripts/imgtool.py"), "verify", "--key",
        str(public_root / "u5-public.pem"), str(source_path)], 30, verification_environment)
    require(verify_code == 0, "Official imgtool signature verification failed")
    directory = HARDWARE_ROOT / f"u5-ota-swap-{args.run_id}"
    require(not directory.exists(), "Refuse existing run outputs; no automatic retry")
    lineage = None
    if args.operation in ("ObserveStagedCandidate", "RecoverCaptureQuarantine"):
        lineage = validate_capture_failure(task, manifest, source, pending)
    if args.operation == "ResetForRevert":
        stage_id = manifest.get("expectedStageRunId", "")
        require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", stage_id), "Fixed prior staging run required")
        stage = read_json(bounded_path(HARDWARE_ROOT / f"u5-ota-swap-{stage_id}/evidence.json", HARDWARE_ROOT))
        require(stage.get("head") == head and stage.get("sourceSha256") == sha(source) and
                stage.get("operation") in ("StageAndBoot", "ObserveStagedCandidate") and stage.get("accepted") is True and
                stage.get("safeRelease") is True and stage.get("version") == manifest["signedUpgrade"]["version"] and
                stage.get("manifestSha256") == sha(manifest_path.read_bytes()),
                "Rollback must follow the exact accepted staging manifest and candidate runtime")
        if stage["operation"] == "ObserveStagedCandidate":
            require(stage.get("stageLineage") == validate_capture_failure(task, manifest, source, pending),
                    "Observed candidate staging lineage changed")
    if args.preflight_only:
        print(json.dumps({"verdict": "preflight-pass-no-hardware", "head": head,
                          "operation": args.operation, "postHeaderResetCount": 0}))
        return
    from agentic_hil.config import load_authoritative_config
    from agentic_hil.coordination import HardwareCoordinator, com_resource, debugger_effect_resources

    config = load_authoritative_config(ROOT)
    require(config.debugger.probe_id == PROBE_ID and config.permissions.allow_probe and
            config.permissions.allow_flash and config.permissions.allow_reset and config.permissions.allow_com_read and
            not config.permissions.allow_raw_debugger_commands and not config.permissions.allow_mass_erase and
            not config.permissions.allow_com_write and config.com_ports["telemetry"].device == "COM24" and
            config.com_ports["telemetry"].baudrate == 115200, "Canonical fixed-scope HIL authority mismatch")
    coordinator = HardwareCoordinator(config, "u5-fixed-ota-swap")
    lease = None
    complete = False
    evidence = {"taskId": TASK_ID, "runId": args.run_id, "operation": args.operation, "head": head,
                "manifestSha256": sha(manifest_path.read_bytes()), "sourceSha256": sha(source),
                "imageBuildEvidenceSha256": sha(bounded_path(manifest["imageBuildEvidence"],
                    ROOT / "artifacts/u5").read_bytes()),
                "officialSignatureVerification": {"exitCode": verify_code, "outputSha256": sha(verify_output)},
                "configSha256": CONFIG_SHA, "probeId": PROBE_ID, "accepted": False,
                "pairedOtaAcceptance": False, "physicalAcceptance": False, "commands": []}
    if lineage is not None:
        evidence["stageLineage"] = lineage
    try:
        if args.operation == "RecoverCaptureQuarantine":
            directory.mkdir()
            target = directory / "evidence.json"
            target.write_text(json.dumps(evidence, indent=2) + "\n", "utf-8")
            evidence.update(recover_capture_incident(task, coordinator))
            target.write_text(json.dumps(evidence, indent=2) + "\n", "utf-8")
            print(json.dumps(evidence, indent=2))
            return
        state = coordinator.status()
        require(state["ok"] and not state["blocked"] and not state["owner_active"] and
                state["quarantine_id"] is None, "U5 resource owned or quarantined")
        lease = coordinator.acquire(*debugger_effect_resources(config), com_resource(config, "telemetry"))
        directory.mkdir()
        if args.operation == "StageAndBoot":
            (directory / "secondary-pending.bin").write_bytes(pending)

        def execute(name, arguments):
            code, output = run_process([str(CLI), *arguments], 120 if name == "stage" else 30)
            (directory / f"{name}.log").write_bytes(output)
            evidence["commands"].append({"name": name, "arguments": arguments, "exitCode": code,
                                         "outputSha256": sha(output)})
            return code, output.decode("utf-8", errors="replace")

        def capture(path):
            code, output = run_process(["pwsh", "-NoProfile", "-File", str(ROOT / "tools/Capture-U5Serial.ps1"),
                "-Port", "COM24", "-BaudRate", "115200", "-OutputPath", str(path),
                "-MaxCaptureSeconds", "90", "-MinimumRecords", "65"], 100)
            (directory / "serial-capture.log").write_bytes(output)
            require(code == 0, "Passive COM24 runtime capture failed")

        evidence.update(perform(args.operation, manifest, directory, execute, capture))
        require(sha(source_path.read_bytes()) == sha(source), "Formal release input changed during HIL")
        complete = True
        evidence["claim"] = "bounded-U5-swap-runtime-diagnostic-only-not-product-or-paired-acceptance"
    except Exception as exc:
        evidence["failure"] = str(exc)
        raise
    finally:
        try:
            if lease is not None:
                finalize(lease, evidence, directory, coordinator, complete)
                if complete:
                    print(json.dumps(evidence, indent=2))
        finally:
            coordinator.close()


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(f"Fixed U5 OTA operation refused/failed: {exc}")
