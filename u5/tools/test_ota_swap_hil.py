"""Hardware-free regression of the actual U5 swap runner command sequence."""

import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import Mock, patch

SPEC = importlib.util.spec_from_file_location("ota_swap_hil", Path(__file__).with_name("ota_swap_hil.py"))
HIL = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(HIL)
HEAD = "a" * 40


def header(version):
    result = bytearray(32)
    struct.pack_into("<I", result, 0, 0x96F3B83D)
    struct.pack_into("<H", result, 8, 0x200)
    parts = version.replace("+", ".").split(".")
    struct.pack_into("<BBHI", result, 20, *map(int, parts))
    return bytes(result)


def fixture():
    task = {"taskId": HIL.TASK_ID, "profile": "u5-firmware", "status": "in-progress",
            "permissions": {name: True for name in ("cli", "hardware", "flash", "reset", "serialRead")},
            "sourceBinding": {"verifiedCheckpoint": HEAD},
            "gateStatus": {key: "passed" for key in ("quality", "build", "host", "review")}}
    task["permissions"].update({key: False for key in
        ("serialWrite", "debug", "optionByte", "eFuse", "signing", "remote")})
    manifest = {"kind": "u5-ota-hil-image-v1", "commit": HEAD, "runnerCommit": HEAD,
                "sourceFirmwareCommit": HEAD, "imageBuildCommit": HEAD, "version": "1.0.1+0",
                "securityCounter": 20, "signedUpgrade": {"version": "1.0.2+0", "securityCounter": 21,
                "slotAddress": HIL.SECONDARY, "bytes": HIL.SLOT_BYTES, "signedImageBytes": 512}}
    return task, {"task": f"tasks/{HIL.TASK_ID}.json"}, manifest


class SwapHilTests(unittest.TestCase):
    def test_verified_clean_current_head_control(self):
        HIL.validate_authority(*fixture(), HEAD, "task checkpoint: desktop passed", "")

    def test_wip_dirty_stale_build_and_gate_are_rejected(self):
        cases = ("wip", "dirty", "commit", "runnerCommit", "sourceFirmwareCommit",
                 "imageBuildCommit", "checkpoint", "gate", "permission", "governance")
        for case in cases:
            with self.subTest(case=case):
                task, governance, manifest = fixture()
                title, dirty = "task checkpoint: verified", ""
                if case == "wip": title = "task checkpoint-wip: pending"
                elif case == "dirty": dirty = " M tools/Invoke-OtaSwapHil.ps1"
                elif case in manifest: manifest[case] = "b" * 40
                elif case == "checkpoint": task["sourceBinding"]["verifiedCheckpoint"] = "b" * 40
                elif case == "gate": task["gateStatus"]["host"] = "pending"
                elif case == "permission": task["permissions"]["debug"] = True
                elif case == "governance": governance["task"] = "tasks/other.json"
                with self.assertRaises(ValueError):
                    HIL.validate_authority(task, governance, manifest, HEAD, title, dirty)

    def test_trailer_is_derived_without_mutating_signed_input(self):
        source = b"\x01" * 512 + b"\xff" * (HIL.SLOT_BYTES - 512)
        result = HIL.pending_image(source, 512)
        self.assertEqual(result[:-48], source[:-48])
        self.assertEqual(result[-48], 2)
        self.assertEqual(result[-16:], HIL.TRAILER_MAGIC)
        self.assertEqual(source[-48:], b"\xff" * 48)
        with self.assertRaises(ValueError): HIL.pending_image(source[:-1], 512)
        with self.assertRaises(ValueError): HIL.pending_image(result, 512)

    def run_sequence(self, operation, changed=False, failed_read=False, reset_runtime=False, wrong_initial=False,
                     failed_poll=False):
        _, _, manifest = fixture()
        expected = manifest["version"] if operation == "ResetForRevert" else manifest["signedUpgrade"]["version"]
        calls = []
        with tempfile.TemporaryDirectory(prefix="u5-swap-behavior-") as temp:
            directory = Path(temp)
            def execute(name, args):
                calls.append((name, args))
                if name.startswith("read"):
                    if failed_read and name == "read-after": return 1, "failed"
                    if failed_poll and name.startswith("read-before"): return 1, "failed"
                    value = "1.0.1+0" if changed and name == "read-after" else expected
                    if name == "read-initial":
                        value = manifest["version"] if operation == "StageAndBoot" else manifest["signedUpgrade"]["version"]
                        if wrong_initial: value = "0.0.0+0"
                    Path(args[args.index("-u") + 3]).write_bytes(header(value))
                return 0, "Download verified successfully"
            def capture(path):
                rows = [{"event": "u5_runtime", "ts_ms": 1000 + i * 1000, "scheduler_ready": 1,
                         "runtime_fault": 0, "ui_fault": 0, "watchdog_starvations": 0,
                         "movement_fault": 2} for i in range(35)]
                if reset_runtime: rows[20]["ts_ms"] = 0
                path.write_text("\n".join(json.dumps(row) for row in rows), "utf-8")
            result = HIL.perform(operation, manifest, directory, execute, capture, wait=lambda _: None)
        return result, calls

    def test_candidate_has_only_initial_reset_and_read_resumes_core(self):
        result, calls = self.run_sequence("StageAndBoot")
        self.assertEqual([name for name, _ in calls], ["read-initial", "stage", "read-before-000", "read-after"])
        self.assertEqual(sum(args.count("-rst") for _, args in calls), 1)
        for name, args in calls:
            if name == "stage": continue
            self.assertEqual(args[-1], "-run")
            self.assertNotIn("-rst", args)
            self.assertNotIn("-d", args)
        self.assertEqual(result["postHeaderResetCount"], 0)
        self.assertFalse(result["runtime"]["physicalPowerOrActuatorAcceptance"])

    def test_revert_is_one_reset_with_no_program_or_erase(self):
        result, calls = self.run_sequence("ResetForRevert")
        self.assertEqual([name for name, _ in calls[:2]], ["read-initial", "reset"])
        self.assertEqual(sum(args.count("-rst") for _, args in calls), 1)
        self.assertTrue(all("-d" not in args and "-e" not in args for _, args in calls))
        self.assertEqual(result["version"], "1.0.1+0")

    def test_existing_candidate_observation_never_resets_or_writes(self):
        result, calls = self.run_sequence("ObserveStagedCandidate")
        self.assertEqual([name for name, _ in calls], ["read-initial", "read-before-000", "read-after"])
        self.assertTrue(all("-rst" not in args and "-d" not in args and "-e" not in args
                            and args[-1] == "-run" for _, args in calls))
        self.assertEqual(result["intentionalResetCount"], 0)
        self.assertEqual(result["version"], "1.0.2+0")
        for options in ({"changed": True}, {"failed_read": True}, {"reset_runtime": True}, {"wrong_initial": True},
                        {"failed_poll": True}):
            with self.subTest(options=options), self.assertRaises(ValueError):
                self.run_sequence("ObserveStagedCandidate", **options)

    def test_startup_is_retained_but_not_counted_as_ready_observation(self):
        startup = [{"event": "u5_runtime", "ts_ms": 0, "scheduler_ready": 0,
                    "runtime_fault": 0, "ui_fault": 0, "watchdog_starvations": 0}] * 2
        ready = [{"event": "u5_runtime", "ts_ms": 1000 + i * 1000, "scheduler_ready": 1,
                  "runtime_fault": 0, "ui_fault": 0, "watchdog_starvations": 0} for i in range(38)]
        with tempfile.TemporaryDirectory(prefix="u5-swap-startup-") as temp:
            path = Path(temp) / "runtime.jsonl"
            path.write_text("\n".join(json.dumps(row) for row in startup + ready), "utf-8")
            result = HIL.runtime_summary(path)
            self.assertEqual((result["records"], result["rawRecords"], result["startupRecords"],
                              result["spanMs"]), (38, 40, 2, 37000))
            self.assertEqual(len(path.read_text("utf-8").splitlines()), 40)

    def test_startup_does_not_hide_fault_restart_or_short_ready_window(self):
        for case in ("too-many-startup", "nonzero-startup-time", "startup-fault", "ready-drop",
                     "restart", "too-few-ready", "short-span"):
            with self.subTest(case=case), tempfile.TemporaryDirectory(prefix="u5-swap-startup-") as temp:
                rows = [{"event": "u5_runtime", "ts_ms": 0, "scheduler_ready": 0,
                         "runtime_fault": 0, "ui_fault": 0, "watchdog_starvations": 0} for _ in range(2)]
                rows += [{"event": "u5_runtime", "ts_ms": 1000 + i * 1000, "scheduler_ready": 1,
                          "runtime_fault": 0, "ui_fault": 0, "watchdog_starvations": 0} for i in range(38)]
                if case == "too-many-startup": rows.insert(0, dict(rows[0]))
                elif case == "nonzero-startup-time": rows[0]["ts_ms"] = 1
                elif case == "startup-fault": rows[0]["runtime_fault"] = 1
                elif case == "ready-drop": rows[20]["scheduler_ready"] = 0
                elif case == "restart": rows[20]["ts_ms"] = 0
                elif case == "too-few-ready": rows = rows[:36]
                elif case == "short-span":
                    for row in rows[2:]: row["ts_ms"] //= 100
                path = Path(temp) / "runtime.jsonl"
                path.write_text("\n".join(json.dumps(row) for row in rows), "utf-8")
                with self.assertRaises(ValueError): HIL.runtime_summary(path)

    def test_only_exact_verified_write_capture_failure_can_be_observed(self):
        for case in ("control", "evidence-hash", "accepted", "failure", "source", "head",
                     "command", "log", "pending", "candidate", "unreviewed"):
            with self.subTest(case=case), tempfile.TemporaryDirectory(prefix="u5-swap-lineage-") as temp:
                task, _, manifest = fixture()
                root = Path(temp)
                hardware = root / "hardware"
                directory = hardware / "u5-ota-swap-prior"
                directory.mkdir(parents=True)
                source = header("1.0.2+0") + b"\x01" * (512 - 32) + b"\xff" * (HIL.SLOT_BYTES - 512)
                pending = HIL.pending_image(source, 512)
                (directory / "secondary-pending.bin").write_bytes(pending)
                (directory / "primary-before-000.bin").write_bytes(header("1.0.2+0"))
                commands = []
                for name, args in (("read-initial", HIL.command("read-resume", directory / "primary-initial.bin")),
                                   ("stage", HIL.command("stage", directory / "secondary-pending.bin")),
                                   ("read-before-000", HIL.command("read-resume", directory / "primary-before-000.bin"))):
                    output = b"Download verified successfully" if name == "stage" else b"read/resume"
                    (directory / f"{name}.log").write_bytes(output)
                    commands.append({"name": name, "arguments": args, "exitCode": 0,
                                     "outputSha256": HIL.sha(output)})
                stage = {"taskId": HIL.TASK_ID, "runId": "prior", "operation": "StageAndBoot", "head": HEAD,
                         "manifestSha256": "f" * 64, "sourceSha256": HIL.sha(source), "configSha256": HIL.CONFIG_SHA,
                         "probeId": HIL.PROBE_ID, "failure": "Passive COM24 runtime capture failed", "accepted": False,
                         "operationVerified": False, "officialSignatureVerification": {"exitCode": 0}, "commands": commands}
                if case == "accepted": stage["accepted"] = True
                elif case == "failure": stage["failure"] = "Secondary write/verify failed"
                elif case == "source": stage["sourceSha256"] = "0" * 64
                elif case == "head": stage["head"] = "b" * 40
                elif case == "command": commands[-1]["arguments"][-1] = "-rst"
                elif case == "log": (directory / "stage.log").write_bytes(b"changed")
                elif case == "pending": (directory / "secondary-pending.bin").write_bytes(source)
                elif case == "candidate": (directory / "primary-before-000.bin").write_bytes(header("1.0.1+0"))
                evidence = directory / "evidence.json"
                evidence.write_text(json.dumps(stage), "utf-8")
                binding = {"runId": "prior", "head": HEAD, "manifestSha256": "f" * 64,
                           "evidenceSha256": HIL.sha(evidence.read_bytes()), "candidateHeader": "primary-before-000.bin",
                           "candidateHeaderSha256": HIL.sha(header("1.0.2+0"))}
                if case == "evidence-hash": binding["evidenceSha256"] = "0" * 64
                task["captureFailureStage"] = binding
                manifest["captureFailureStage"] = dict(binding)
                if case == "unreviewed": task["captureFailureStage"] = {}
                with patch.object(HIL, "ROOT", root), patch.object(HIL, "HARDWARE_ROOT", hardware):
                    if case == "control":
                        result = HIL.validate_capture_failure(task, manifest, source, pending)
                        self.assertFalse(result["priorAccepted"])
                    else:
                        with self.assertRaises(ValueError):
                            HIL.validate_capture_failure(task, manifest, source, pending)

    def test_capture_recovery_is_incident_bound_and_never_touches_target(self):
        task, _, _ = fixture()
        task["permissions"]["captureFailureRecovery"] = True
        task["userConfirmedUsbOnlyBatteryAndActuatorsDisconnected"] = True
        task["captureFailureStage"] = {"quarantineId": "c" * 32}
        coordinator = Mock()
        coordinator.status.side_effect = [
            {"ok": True, "blocked": True, "owner_active": False, "quarantine_id": "c" * 32},
            {"ok": True, "blocked": False, "owner_active": False, "quarantine_id": None}]
        coordinator.recover.return_value = {"ok": True, "recovered_quarantine_id": "c" * 32,
                                             "resumed": False, "config_change_accepted": False}
        result = HIL.recover_capture_incident(task, coordinator)
        self.assertFalse(result["accepted"])
        self.assertEqual(result["intentionalResetCount"], 0)
        coordinator.acquire.assert_not_called()
        coordinator.recover.assert_called_once_with(safe_state_confirmed=True, quarantine_id="c" * 32,
                                                   accept_config_change=False)

    def test_recovery_refuses_changed_incident_owner_isolation_and_override(self):
        for case in ("permission", "isolation", "owner", "incident", "override", "resumed", "failed", "after"):
            with self.subTest(case=case):
                task, _, _ = fixture()
                task["permissions"]["captureFailureRecovery"] = case != "permission"
                task["userConfirmedUsbOnlyBatteryAndActuatorsDisconnected"] = case != "isolation"
                task["captureFailureStage"] = {"quarantineId": "c" * 32}
                coordinator = Mock()
                coordinator.status.side_effect = [
                    {"ok": True, "blocked": True, "owner_active": case == "owner",
                     "quarantine_id": "d" * 32 if case == "incident" else "c" * 32},
                    {"ok": True, "blocked": case == "after", "owner_active": False, "quarantine_id": None}]
                coordinator.recover.return_value = {"ok": case != "failed", "recovered_quarantine_id": "c" * 32,
                                                     "resumed": case == "resumed", "config_change_accepted": case == "override"}
                with self.assertRaises(ValueError): HIL.recover_capture_incident(task, coordinator)
                coordinator.acquire.assert_not_called()

    def test_post_capture_rollback_and_failed_read_fail(self):
        for options in ({"changed": True}, {"failed_read": True}, {"reset_runtime": True}, {"wrong_initial": True},
                        {"failed_poll": True}):
            with self.subTest(options=options), self.assertRaises(ValueError):
                self.run_sequence("StageAndBoot", **options)

    def test_read_command_never_resets_or_restarts_at_an_address(self):
        args = HIL.command("read-resume", Path("header.bin"))
        self.assertEqual(args[-1], "-run")
        self.assertNotIn("-rst", args)
        self.assertNotIn("-g", args)
        with self.assertRaises(ValueError): HIL.command("arbitrary")

    def test_safe_release_required_before_acceptance(self):
        with tempfile.TemporaryDirectory(prefix="u5-swap-release-") as temp:
            directory = Path(temp)
            lease = Mock()
            lease.release.return_value = True
            coordinator = Mock()
            coordinator.status.return_value = {"ok": True, "blocked": False, "owner_active": False,
                                                "quarantine_id": None}
            evidence = {}
            HIL.finalize(lease, evidence, directory, coordinator, True)
            self.assertTrue(HIL.read_json(directory / "evidence.json")["accepted"])
            lease.release.assert_called_once_with(safe_state_confirmed=True, processes_reaped=True, audit_ok=True)

    def test_failed_release_or_quarantine_cannot_persist_acceptance(self):
        for returned, blocked in ((False, False), (True, True)):
            with self.subTest(returned=returned, blocked=blocked), tempfile.TemporaryDirectory(
                    prefix="u5-swap-release-") as temp:
                directory = Path(temp)
                lease = Mock()
                lease.release.return_value = returned
                coordinator = Mock()
                coordinator.status.return_value = {"ok": True, "blocked": blocked, "owner_active": False,
                                                    "quarantine_id": None}
                with self.assertRaises(ValueError): HIL.finalize(lease, {}, directory, coordinator, True)
                self.assertFalse(HIL.read_json(directory / "evidence.json")["accepted"])

    def test_failed_operation_quarantines_without_acceptance(self):
        with tempfile.TemporaryDirectory(prefix="u5-swap-release-") as temp:
            directory = Path(temp)
            lease = Mock()
            lease.release.return_value = False
            HIL.finalize(lease, {}, directory, Mock(), False)
            self.assertFalse(HIL.read_json(directory / "evidence.json")["accepted"])
            lease.release.assert_called_once_with(safe_state_confirmed=False, processes_reaped=True, audit_ok=True)

    def test_broken_audit_cannot_release_as_safe(self):
        with tempfile.TemporaryDirectory(prefix="u5-swap-release-") as temp:
            lease = Mock()
            with self.assertRaises(OSError):
                HIL.finalize(lease, {}, Path(temp) / "missing", Mock(), True)
            lease.release.assert_called_once_with(safe_state_confirmed=False, processes_reaped=True, audit_ok=False)


if __name__ == "__main__":
    unittest.main(verbosity=2)
