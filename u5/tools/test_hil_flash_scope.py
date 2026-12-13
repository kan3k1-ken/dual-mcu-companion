import os
import struct
import tempfile
import unittest
from pathlib import Path

import yaml

from hil_flash_scope import (
    GuardError,
    EXPECTED_PLAN,
    EXPECTED_TARGET,
    parse_elf_load_ranges,
    validate_authority,
    validate_external_config,
    validate_flash_scope,
    validate_hil_manifest,
    validate_reactor_plan,
    validate_report,
)


def make_elf(segments):
    program_offset = 52
    header = bytearray(program_offset + 32 * len(segments))
    header[:7] = b"\x7fELF\x01\x01\x01"
    struct.pack_into("<HHIIIII", header, 16, 2, 40, 1, 0, program_offset, 0, 0)
    struct.pack_into("<HHHHHH", header, 40, 52, 32, len(segments), 0, 0, 0)
    payloads = []
    for index, (paddr, filesz, memsz) in enumerate(segments):
        data_offset = len(header) + sum(map(len, payloads))
        struct.pack_into("<IIIIIIII", header, program_offset + 32 * index,
                         1, data_offset, paddr, paddr, filesz, memsz, 5, 4)
        payloads.append(bytes([index + 1]) * filesz)
    return bytes(header) + b"".join(payloads)


class ElfLayoutTests(unittest.TestCase):
    def parse(self, segments):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.elf"
            path.write_bytes(make_elf(segments))
            return parse_elf_load_ranges(path)

    def test_reports_program_and_page_aligned_erase_spans(self):
        program, erase = self.parse([(0x08021001, 4, 4), (0x08021005, 3, 3)])
        self.assertEqual(program, [(0x08021001, 0x08021008)])
        self.assertEqual(erase, [(0x08020000, 0x08022000)])

    def test_ignores_bss_only_load_segments(self):
        program, erase = self.parse([(0x08021000, 4, 4), (0x20000000, 0, 0x400)])
        self.assertEqual(program, [(0x08021000, 0x08021004)])
        self.assertEqual(erase, [(0x08020000, 0x08022000)])

    def test_rejects_non_flash_file_backed_load(self):
        with self.assertRaisesRegex(GuardError, "outside U5 non-secure Flash"):
            self.parse([(0x20000000, 4, 4)])

    def test_rejects_truncated_program_header_table(self):
        malformed = bytearray(make_elf([(0x08021000, 4, 4)]))
        struct.pack_into("<I", malformed, 28, 0xFFFFFFF0)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad.elf"
            path.write_bytes(malformed)
            with self.assertRaisesRegex(GuardError, "program-header table exceeds"):
                parse_elf_load_ranges(path)

    def test_rejects_bad_machine_and_segment_sizes(self):
        image = bytearray(make_elf([(0x08021000, 4, 4)]))
        struct.pack_into("<H", image, 18, 0x28 + 1)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad-machine.elf"
            path.write_bytes(image)
            with self.assertRaisesRegex(GuardError, "ARM ELF32"):
                parse_elf_load_ranges(path)
        image = bytearray(make_elf([(0x08021000, 4, 4)]))
        struct.pack_into("<I", image, 52 + 20, 2)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad-size.elf"
            path.write_bytes(image)
            with self.assertRaisesRegex(GuardError, "file/memory bounds"):
                parse_elf_load_ranges(path)


class FlashScopeTests(unittest.TestCase):
    def test_requires_exact_program_and_erase_ranges(self):
        scope = {
            "flashScope": {
                "programRanges": [{"start": "0x08021000", "endExclusive": "0x08021004"}],
                "eraseRanges": [{"start": "0x08020000", "endExclusive": "0x08022000"}],
                "maintenanceClass": "application",
            }
        }
        result = validate_flash_scope(scope, [(0x08021000, 0x08021004)], [(0x08020000, 0x08022000)])
        self.assertEqual(result["maintenanceClass"], "application")
        scope["flashScope"]["eraseRanges"][0]["endExclusive"] = "0x08024000"
        with self.assertRaisesRegex(GuardError, "do not exactly match"):
            validate_flash_scope(scope, [(0x08021000, 0x08021004)], [(0x08020000, 0x08022000)])

    def test_bootloader_overlap_requires_recovery_class(self):
        ranges = [(0x08001000, 0x08001004)]
        erases = [(0x08000000, 0x08002000)]
        scope = {"flashScope": {
            "programRanges": [{"start": ranges[0][0], "endExclusive": ranges[0][1]}],
            "eraseRanges": [{"start": erases[0][0], "endExclusive": erases[0][1]}],
            "maintenanceClass": "application",
        }}
        with self.assertRaisesRegex(GuardError, "bootloader-recovery"):
            validate_flash_scope(scope, ranges, erases)
        scope["flashScope"]["maintenanceClass"] = "bootloader-recovery"
        self.assertEqual(validate_flash_scope(scope, ranges, erases)["maintenanceClass"], "bootloader-recovery")

    def test_persistent_tail_is_never_allowed(self):
        start = 0x081D4000
        scope = {"flashScope": {
            "programRanges": [{"start": start, "endExclusive": start + 4}],
            "eraseRanges": [{"start": start, "endExclusive": start + 0x2000}],
            "maintenanceClass": "primary-recovery",
        }}
        with self.assertRaisesRegex(GuardError, "persistent/configuration tail"):
            validate_flash_scope(scope, [(start, start + 4)], [(start, start + 0x2000)])

    def test_generic_runner_never_writes_secondary_slot(self):
        start = 0x080F0000
        scope = {"flashScope": {
            "programRanges": [{"start": start, "endExclusive": start + 4}],
            "eraseRanges": [{"start": start, "endExclusive": start + 0x2000}],
            "maintenanceClass": "application",
        }}
        with self.assertRaisesRegex(GuardError, "Primary image region"):
            validate_flash_scope(scope, [(start, start + 4)], [(start, start + 0x2000)])
        scope["flashScope"]["maintenanceClass"] = "bootloader-recovery"
        boot_program = (0x08001000, 0x08001004)
        boot_erase = (0x08000000, 0x08002000)
        scope["flashScope"]["programRanges"].insert(0, {"start": boot_program[0], "endExclusive": boot_program[1]})
        scope["flashScope"]["eraseRanges"].insert(0, {"start": boot_erase[0], "endExclusive": boot_erase[1]})
        with self.assertRaisesRegex(GuardError, "Bootloader and Primary only"):
            validate_flash_scope(scope, [boot_program, (start, start + 4)], [boot_erase, (start, start + 0x2000)])


class AuthorizationTests(unittest.TestCase):
    def setUp(self):
        self.task_id = "u5-test-task"
        self.task = {"taskId": self.task_id, "profile": "u5-firmware", "status": "in-progress",
                     "permissions": {"cli": True, "hardware": True, "flash": True, "reset": True}}
        self.governance = {"task": f"tasks/{self.task_id}.json"}

    def test_active_matching_task_authorizes(self):
        validate_authority(self.task_id, self.governance, self.task, require_hardware=True)

    def test_rejects_wrong_task_state_hold_or_missing_permissions(self):
        cases = []
        wrong_governance = {"task": "tasks/other.json"}
        cases.append((wrong_governance, self.task))
        stale = dict(self.task, status="blocked")
        cases.append((self.governance, stale))
        held = dict(self.task, validationHold={"active": True})
        cases.append((self.governance, held))
        no_flash = dict(self.task, permissions={"cli": True, "hardware": True, "flash": False, "reset": True})
        cases.append((self.governance, no_flash))
        for governance, task in cases:
            with self.subTest(task=task, governance=governance), self.assertRaises(GuardError):
                validate_authority(self.task_id, governance, task, require_hardware=True)

    def test_preflight_does_not_authorize_a_hardware_action(self):
        task = dict(self.task, permissions={"cli": True, "hardware": False, "flash": False, "reset": False})
        validate_authority(self.task_id, self.governance, task, require_hardware=False)
        with self.assertRaisesRegex(GuardError, "hardware"):
            validate_authority(self.task_id, self.governance, task, require_hardware=True)


class ReactorPlanTests(unittest.TestCase):
    def test_rejects_extra_hardware_action_or_image(self):
        good = {
            "version": 1,
            "name": "u5-v1-board-closure",
            "steps": [
                {"device": "dut", "action": "uart_open", "clear_buffer": True},
                {"device": "dut", "action": "flash", "image_path": "u5/target/artifacts/build/target.elf", "reset_after_flash": True},
                {"device": "dut", "action": "uart_close"},
            ],
        }
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "plan.yaml"
            path.write_text(yaml.safe_dump(good), encoding="utf-8")
            validate_reactor_plan(path, "u5/target/artifacts/build/target.elf")
            good["steps"].insert(1, {"device": "dut", "action": "reset"})
            path.write_text(yaml.safe_dump(good), encoding="utf-8")
            with self.assertRaisesRegex(GuardError, "exactly uart_open"):
                validate_reactor_plan(path, "u5/target/artifacts/build/target.elf")

    def test_rejects_unbound_flash_image(self):
        plan = {
            "version": 1, "name": "u5-v1-board-closure", "steps": [
                {"device": "dut", "action": "uart_open", "clear_buffer": True},
                {"device": "dut", "action": "flash", "image_path": "other.elf", "reset_after_flash": True},
                {"device": "dut", "action": "uart_close"},
            ]
        }
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "plan.yaml"
            path.write_text(yaml.safe_dump(plan), encoding="utf-8")
            with self.assertRaisesRegex(GuardError, "unapproved action"):
                validate_reactor_plan(path, "u5/target/artifacts/build/target.elf")


class ExternalConfigTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.path = self.root / "config.yaml"
        self.config = {
            "workspace_root": str(self.root),
            "target": {"name": "stm32u575-u5-board", "controller": "stlink-v3minie-through-fs-link-j3"},
            "devices": {"dut": {"debugger": "flash-stlink", "uart": "telemetry"}},
            "debugger": {"probe_id": "probe", "resource_id": "resource", "target_type": "STM32U575RITx"},
            "debuggers": {"flash-stlink": {"type": "stlink", "target_type": "STM32U575RITx", "probe_id": "probe", "resource_id": "resource"}},
            "permissions": {
                "allow_probe": True, "allow_flash": True, "allow_reset": True, "allow_com_read": True,
                "allow_com_write": False, "allow_can_read": False, "allow_can_write": False,
                "allow_adapter_read": False, "allow_adapter_write": False,
                "allow_raw_debugger_commands": False, "allow_mass_erase": False,
            },
            "artifacts": {"allowed_roots": ["u5/target/artifacts/build"], "allow_upload": False},
            "com_ports": {"telemetry": {"device": "COM24", "resource_id": "u5-uart-com20", "baudrate": 115200}},
        }

    def test_accepts_bound_u5_config_and_rejects_extra_permission(self):
        self.path.write_text(yaml.safe_dump(self.config), encoding="utf-8")
        validate_external_config(self.path, self.root, "u5/target/artifacts/build/target.elf")
        self.config["permissions"]["allow_raw_debugger_commands"] = True
        self.path.write_text(yaml.safe_dump(self.config), encoding="utf-8")
        with self.assertRaisesRegex(GuardError, "unsafe permission"):
            validate_external_config(self.path, self.root, "u5/target/artifacts/build/target.elf")

    def test_rejects_changed_probe_and_uart_bindings(self):
        self.config["debugger"]["probe_id"] = "other-probe"
        self.path.write_text(yaml.safe_dump(self.config), encoding="utf-8")
        with self.assertRaisesRegex(GuardError, "inconsistent probe"):
            validate_external_config(self.path, self.root, "u5/target/artifacts/build/target.elf")
        self.config["debugger"]["probe_id"] = "probe"
        self.config["com_ports"]["telemetry"]["device"] = "COM23"
        self.path.write_text(yaml.safe_dump(self.config), encoding="utf-8")
        with self.assertRaisesRegex(GuardError, "telemetry UART"):
            validate_external_config(self.path, self.root, "u5/target/artifacts/build/target.elf")


class HilManifestTests(unittest.TestCase):
    def test_accepts_canonical_u5_profile_and_rejects_artifact_drift(self):
        manifest = {"authority": "agentic-hil", "requiresUserAuthorization": True,
                    "targets": {"u5": dict(EXPECTED_TARGET)}}
        self.assertEqual(validate_hil_manifest(manifest)["reactorPlan"], EXPECTED_PLAN)
        manifest["targets"]["u5"]["artifactPath"] = "other.elf"
        with self.assertRaisesRegex(GuardError, "fixed board/artifact contract"):
            validate_hil_manifest(manifest)


def make_report(artifact, artifact_sha):
    safe_result = {"ok": True, "audit_ok": True, "cleanup_required": False, "quarantined": False}
    opened = dict(safe_result)
    flash = dict(safe_result, tool="flash_firmware", success_confirmed=True, verify=True,
                 reset_after_flash=True, artifact={"path": artifact, "sha256": artifact_sha},
                 lease_state="released", safe_state_confirmed=True, processes_reaped=True, quarantine_id=None)
    closed = dict(safe_result, lease_state="released", safe_state_confirmed=True, processes_reaped=True)
    return {
        "ok": True, "audit_ok": True, "cleanup_ok": True, "cleanup_errors": [],
        "steps": [
            {"index": 1, "device": "dut", "action": "uart_open", "result": opened},
            {"index": 2, "device": "dut", "action": "flash", "result": flash},
            {"index": 3, "device": "dut", "action": "uart_close", "result": closed},
        ],
    }


class ReactorReportTests(unittest.TestCase):
    def test_requires_fresh_report_matching_the_bound_artifact(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "last-report.json"
            path.write_text('{"old":true}', encoding="utf-8")
            before_stat = path.stat()
            before_hash = "0" * 64
            path.write_text(__import__("json").dumps(make_report(
                "u5/target/artifacts/build/target.elf", "a" * 64)), encoding="utf-8")
            os.utime(path, ns=(before_stat.st_mtime_ns + 1000000, before_stat.st_mtime_ns + 1000000))
            result = validate_report(path, before_sha256=before_hash,
                                     before_mtime_ns=before_stat.st_mtime_ns,
                                     started_mtime_ns=before_stat.st_mtime_ns,
                                     artifact="u5/target/artifacts/build/target.elf", artifact_sha256="a" * 64)
            self.assertTrue(result["verified"])

    def test_rejects_stale_report_and_wrong_artifact_hash(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "last-report.json"
            path.write_text(__import__("json").dumps(make_report(
                "u5/target/artifacts/build/target.elf", "a" * 64)), encoding="utf-8")
            stat = path.stat()
            with self.assertRaisesRegex(GuardError, "unchanged"):
                validate_report(path, before_sha256=__import__("hashlib").sha256(path.read_bytes()).hexdigest(),
                                before_mtime_ns=stat.st_mtime_ns - 1,
                                started_mtime_ns=stat.st_mtime_ns - 2,
                                artifact="u5/target/artifacts/build/target.elf", artifact_sha256="a" * 64)
            path.write_text(__import__("json").dumps(make_report(
                "u5/target/artifacts/build/target.elf", "b" * 64)), encoding="utf-8")
            os.utime(path, ns=(stat.st_mtime_ns + 1000000, stat.st_mtime_ns + 1000000))
            with self.assertRaisesRegex(GuardError, "exact artifact"):
                validate_report(path, before_sha256="0" * 64,
                                before_mtime_ns=stat.st_mtime_ns,
                                started_mtime_ns=stat.st_mtime_ns,
                                artifact="u5/target/artifacts/build/target.elf", artifact_sha256="a" * 64)


if __name__ == "__main__":
    unittest.main(verbosity=2)
