"""Synthetic authority only; actual imgtool and unchanged C Trust implementation."""

import argparse
import copy
import importlib.util
import json
import os
import shutil
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec

BOARD = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(BOARD / "tools"))
SPEC = importlib.util.spec_from_file_location("bootstrap", BOARD / "tools/cota_trust_bootstrap.py")
m = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(m)
REAL_SOURCE_BINDING = m.source_binding
CODEC = None
CLEAN_HEAD_CLI = False


def rollback_record(counter):
    body = struct.pack("<III", 0x52424B31, counter, 7)
    return body + struct.pack("<I", zlib.crc32(body))


class BootstrapTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="synthetic-u5-trust-")
        cls.root = Path(cls.temporary.name)
        cls.boot = ec.generate_private_key(ec.SECP256R1())
        cls.cota = ec.generate_private_key(ec.SECP256R1())
        for name, key in (("boot", cls.boot), ("cota", cls.cota)):
            (cls.root / f"{name}-public.pem").write_bytes(key.public_key().public_bytes(
                serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        # Only this throwaway synthetic boot key signs a fixture, never a production root.
        (cls.root / "boot-private.pem").write_bytes(cls.boot.private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
            serialization.NoEncryption()))
        (cls.root / "payload.bin").write_bytes(
            struct.pack("<II", 0x200C0000, 0x08020209) + b"\x00\xbf" * 128)
        subprocess.run([sys.executable, str(BOARD / "third_party/mcuboot-2.4.0/scripts/imgtool.py"),
                        "sign", "--key", str(cls.root / "boot-private.pem"), "--align", "16",
                        "--max-align", "16", "--max-sectors", "104", "--version", "1.0.0+22",
                        "--security-counter", "22", "--header-size", "0x200", "--pad-header",
                        "--slot-size", "0xD0000", "--pad", "--confirm",
                        str(cls.root / "payload.bin"), str(cls.root / "primary.bin")],
                       check=True, capture_output=True)
        cls.snapshot = bytearray(b"\xff" * m.maintenance.FLASH_SIZE)
        cls.snapshot[m.maintenance.PRIMARY:m.maintenance.SECONDARY] = (cls.root / "primary.bin").read_bytes()
        cls.snapshot[0x1D4000:0x1D4010] = rollback_record(22)
        for offset in (0, m.maintenance.SECONDARY, 0x1D0000, 0x1D2000,
                       0x1E0000, 0x1FC000, 0x1FE000):
            cls.snapshot[offset:offset + 64] = bytes(range(64))
        cls.fixture_binding = {
            "commit": "f" * 40, "cleanWorktree": True,
            "taskProof": {"taskId": "u5-cota-trust-bootstrap-20261003",
                          "marker": "checkpoint", "commit": "f" * 40,
                          "gateStatus": {name: "passed" for name in ("quality", "host", "build", "review")}},
            "files": {name: m.sha((BOARD / name).read_bytes()) for name in m.SOURCE_FILES},
        }
        cls.codec_hash = m.sha(CODEC.read_bytes())
        cls.point = cls.cota.public_key().public_bytes(
            serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def setUp(self):
        self.work = Path(tempfile.mkdtemp(dir=self.root))
        evidence_root = BOARD.parent / "artifacts/u5/cota-trust-bootstrap-20261003"
        evidence_root.mkdir(parents=True, exist_ok=True)
        self.evidence = tempfile.TemporaryDirectory(prefix="synthetic-", dir=evidence_root)
        self.addCleanup(self.evidence.cleanup)
        self.snapshot_path = self.work / "snapshot.bin"
        self.snapshot_path.write_bytes(self.snapshot)
        self.args = argparse.Namespace(
            snapshot=str(self.snapshot_path), snapshot_sha256=m.sha(self.snapshot),
            boot_public_key=str(self.root / "boot-public.pem"),
            boot_public_key_sha256=m.sha((self.root / "boot-public.pem").read_bytes()),
            cota_public_key=str(self.root / "cota-public.pem"),
            cota_public_key_sha256=m.sha((self.root / "cota-public.pem").read_bytes()),
            codec=str(CODEC), codec_sha256=self.codec_hash,
            output=str(Path(self.evidence.name) / "bundle"))
        # Isolate synthetic fixture provenance; separately test the real source gate.
        self.binding_patcher = patch.object(m, "source_binding", return_value=self.fixture_binding)
        self.binding_mock = self.binding_patcher.start()
        self.addCleanup(self.binding_patcher.stop)

    def change_snapshot(self, offset, data=None):
        snapshot = bytearray(self.snapshot)
        if data is None:
            data = bytes([snapshot[offset] ^ 1])
        snapshot[offset:offset + len(data)] = data
        self.snapshot_path.write_bytes(snapshot)
        self.args.snapshot_sha256 = m.sha(snapshot)

    def assert_refused(self, expression=None):
        with self.assertRaisesRegex((ValueError, OSError, subprocess.CalledProcessError), expression or ".*"):
            m.prepare(self.args)
        self.assertFalse(Path(self.args.output).exists())

    def test_real_provisioning_exact_record_preserves_all_other_flash(self):
        before = self.snapshot_path.read_bytes()
        report = m.prepare(self.args)
        output = Path(self.args.output)
        self.assertEqual(m.verify(self.args), report)
        self.assertEqual({p.name for p in output.iterdir()}, m.ARTIFACT_NAMES)
        record = (output / "trust-record.bin").read_bytes()
        policy = (output / "trust-snapshot.cbor").read_bytes()
        segments = m.maintenance.elf_segments((output / "trust-bootstrap.elf").read_bytes())
        self.assertEqual(segments, [(0x081D8000, record)])
        self.assertEqual(len(record), 544)
        after = bytearray(before)
        after[0x1D8000:0x1D8220] = record
        self.assertEqual(after[:0x1D8000], before[:0x1D8000])
        self.assertEqual(after[0x1D8220:], before[0x1D8220:])
        self.assertEqual(self.snapshot_path.read_bytes(), before)
        self.assertEqual(report["predictedFlashSha256"], m.sha(after))
        self.assertEqual(report["eraseRanges"], [])
        self.assertEqual(report["writeRanges"], [["0x81d8000", "0x81d8220"]])
        self.assertEqual(report["rollbackFloor"], 22)
        self.assertEqual(report["policy"]["generation"], 1)
        self.assertEqual(report["policy"]["policySha256"], m.sha(policy))
        self.assertFalse(report["hardwareExecuted"])
        self.assertFalse(report["flashAuthorized"])
        self.assertFalse(report["privateKeyAccessed"])
        self.assertTrue(report["preparationOnly"])
        readelf = Path(os.environ["STM32_CUBE_CLT_ROOT"]) / "GNU-tools-for-STM32/bin/arm-none-eabi-readelf.exe" if os.environ.get("STM32_CUBE_CLT_ROOT") else Path(shutil.which("arm-none-eabi-readelf") or "arm-none-eabi-readelf")
        self.assertTrue(readelf.is_file(), "Independent ELF parser must be available")
        result = subprocess.run([str(readelf), "-lW", str(output / "trust-bootstrap.elf")],
                                check=True, capture_output=True, text=True)
        loads = [line for line in result.stdout.splitlines() if line.strip().startswith("LOAD")]
        self.assertEqual(len(loads), 1)
        self.assertIn("0x081d8000 0x081d8000 0x00220 0x00220", loads[0])

    def test_independent_cbor_decode_initial_policy(self):
        import cbor2
        record, policy, _ = m.native_record(CODEC, self.point)
        self.assertEqual(cbor2.loads(policy), {
            1: 1, 2: "release", 3: 0,
            4: [{1: bytes.fromhex(m.sha(self.point)), 2: self.point}, None],
        })
        self.assertEqual(struct.unpack_from("<I", record, 8)[0], 1)

    def test_every_record_byte_tamper_and_length_is_refused_by_actual_c(self):
        record, policy, _ = m.native_record(CODEC, self.point)
        key_file = self.work / "point.bin"
        record_file = self.work / "record.bin"
        snapshot_file = self.work / "snapshot.cbor"
        key_file.write_bytes(self.point)
        snapshot_file.write_bytes(policy)
        command = [str(CODEC), "check", str(key_file), str(record_file), str(snapshot_file)]
        for index in range(len(record)):
            with self.subTest(index=index):
                changed = bytearray(record)
                changed[index] ^= 1
                record_file.write_bytes(changed)
                self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
        for data in (record[:-1], record + b"\0"):
            record_file.write_bytes(data)
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)

    def test_every_policy_byte_tamper_is_refused_by_actual_c(self):
        record, policy, _ = m.native_record(CODEC, self.point)
        key_file, record_file, policy_file = (self.work / name for name in ("point", "record", "policy"))
        key_file.write_bytes(self.point)
        record_file.write_bytes(record)
        command = [str(CODEC), "check", str(key_file), str(record_file), str(policy_file)]
        for index in range(len(policy)):
            changed = bytearray(policy)
            changed[index] ^= 1
            policy_file.write_bytes(changed)
            with self.subTest(index=index):
                self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
        for data in (policy[:-1], policy + b"\0"):
            policy_file.write_bytes(data)
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)

    def test_invalid_native_points_and_existing_output_refused(self):
        for point in (b"\0" * 65, b"\x04" + b"\xff" * 64, self.point[:-1], self.point + b"\0"):
            with self.subTest(point=point), self.assertRaises(subprocess.CalledProcessError):
                m.native_record(CODEC, point)
        key_file, record_file, policy_file = (self.work / name for name in ("point", "record", "policy"))
        key_file.write_bytes(self.point)
        record_file.write_bytes(b"sentinel")
        result = subprocess.run([str(CODEC), "encode", str(key_file), str(record_file), str(policy_file)],
                                capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(record_file.read_bytes(), b"sentinel")

    def test_all_input_hash_pins_are_mandatory_and_enforced(self):
        for field in ("snapshot_sha256", "boot_public_key_sha256", "cota_public_key_sha256", "codec_sha256"):
            original = getattr(self.args, field)
            for value in ("0" * 64, "", "not-a-hash", "a" * 63):
                with self.subTest(field=field, value=value):
                    setattr(self.args, field, value)
                    self.assert_refused()
            setattr(self.args, field, original)

    def test_full_snapshot_bounds(self):
        for data in (self.snapshot[:-1], self.snapshot + b"\xff"):
            self.snapshot_path.write_bytes(data)
            self.args.snapshot_sha256 = m.sha(data)
            self.assert_refused("full 2 MiB")

    def test_full_trust_and_admission_pages_must_be_erased(self):
        for offset in (0x1D8000, 0x1D821F, 0x1D9FFF, 0x1DA000, 0x1DBFFF,
                       0x1DC000, 0x1DDFFF, 0x1DE000, 0x1DFFFF):
            with self.subTest(offset=hex(offset)):
                self.change_snapshot(offset)
                self.assert_refused("occupied/corrupt")

    def test_install_journal_requires_erased_full_region(self):
        for offset in (0x1F0000, 0x1F2000, 0x1FBFFF):
            self.change_snapshot(offset)
            self.assert_refused("Install journal is occupied")

    def test_signature_pending_swap_scratch_and_floor_refuse(self):
        for offset in (0x20220, 0xEFFF0, 0xEFFDF, 0xEC000, 0x1BFFF0,
                       0x1C0000, 0x1CFFFF, 0x1D400C, 0x1D4020):
            with self.subTest(offset=hex(offset)):
                self.change_snapshot(offset)
                self.assert_refused()
        self.change_snapshot(0x1D4000, rollback_record(23))
        self.assert_refused("differs from stored rollback floor")

    def test_wrong_and_reused_roots_refuse(self):
        self.args.boot_public_key = self.args.cota_public_key
        self.args.boot_public_key_sha256 = self.args.cota_public_key_sha256
        self.assert_refused("roots must be distinct")
        self.args.cota_public_key = str(self.root / "boot-public.pem")
        self.args.cota_public_key_sha256 = m.sha((self.root / "boot-public.pem").read_bytes())
        self.assert_refused("key hash mismatch")

    def test_non_p256_and_private_key_inputs_refuse(self):
        for key in (ec.generate_private_key(ec.SECP384R1()), self.boot):
            data = key.public_key().public_bytes(serialization.Encoding.PEM,
                serialization.PublicFormat.SubjectPublicKeyInfo) if isinstance(key.curve, ec.SECP384R1) else \
                key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                  serialization.NoEncryption())
            path = self.work / "invalid.pem"
            path.write_bytes(data)
            self.args.cota_public_key = str(path)
            self.args.cota_public_key_sha256 = m.sha(data)
            self.assert_refused()

    def test_approved_der_and_sec1_public_root_encodings(self):
        roots = BOARD.parent / "artifacts/integration/cota-local-release-signer-20260930/public-roots"
        boot = (roots / "u5-public.der").read_bytes()
        cota = (roots / "cota-public.sec1").read_bytes()
        self.assertEqual(m.sha(boot), "9d73bf0dd586ee848052810829d2d9a0383260b04df7c58b06525ebfb86800a7")
        self.assertEqual(m.sha(cota), "defe082ba1c2f231bed3f2b66890f79134099fdec8fc0ad5e876fc9e27d7ee1c")
        boot_key = m.decode_public_key(boot)
        cota_key = m.decode_public_key(cota)
        self.assertIsInstance(boot_key.curve, ec.SECP256R1)
        self.assertIsInstance(cota_key.curve, ec.SECP256R1)
        self.assertNotEqual(m.maintenance.public_der(boot_key),
                            m.maintenance.public_der(cota_key))

    def test_codec_location_and_metadata_are_checked(self):
        args = copy.copy(self.args)
        self.args.codec = str(self.root / "outside.exe")
        Path(self.args.codec).write_bytes(CODEC.read_bytes())
        self.assert_refused("U5 host-tools")
        self.args = args
        record, policy, layout = m.native_record(CODEC, self.point)
        for field, value in (("trustSlot0", 0x081D4000), ("recordBytes", 8192),
                             ("generation", 2), ("epoch", 1), ("activeSlot", 1),
                             ("environment", "development"), ("programBytes", 8),
                             ("flashBytes", 0x100000), ("policySha256", "0" * 64),
                             ("pageBytes", True)):
            changed = dict(layout, **{field: value})
            with self.subTest(field=field), patch.object(m, "native_record", return_value=(record, policy, changed)):
                self.assert_refused("Codec")
        with patch.object(m, "native_record", return_value=(record, policy, dict(layout, extra=1))):
            self.assert_refused("schema")

    def test_output_cannot_overwrite_or_escape_evidence(self):
        for path in (self.work / "outside", self.evidence.name, m.EVIDENCE):
            self.args.output = str(path)
            with self.assertRaises(ValueError):
                m.prepare(self.args)
        self.args.output = str(Path(self.evidence.name) / "bundle")
        m.prepare(self.args)
        before = (Path(self.args.output) / "manifest.json").read_bytes()
        with self.assertRaisesRegex(ValueError, "Output already exists"):
            m.prepare(self.args)
        self.assertEqual((Path(self.args.output) / "manifest.json").read_bytes(), before)

    def test_public_bundle_refuses_each_artifact_and_manifest_tamper(self):
        m.prepare(self.args)
        output = Path(self.args.output)
        for name in sorted(m.ARTIFACT_NAMES):
            path = output / name
            original = path.read_bytes()
            if name == "manifest.json":
                data = json.loads(original)
                data["flashAuthorized"] = True
                path.write_text(json.dumps(data), encoding="utf-8")
            else:
                path.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
            with self.subTest(name=name), self.assertRaises(ValueError):
                m.verify(self.args)
            path.write_bytes(original)
        manifest = output / "manifest.json"
        original = manifest.read_bytes()
        manifest.write_bytes(original.replace(b'"flashAuthorized": false',
            b'"flashAuthorized": true, "flashAuthorized": false'))
        with self.assertRaisesRegex(ValueError, "manifest mismatch"):
            m.verify(self.args)
        manifest.write_bytes(original)
        extra = output / "full-flash.bin"
        extra.write_bytes(b"\0")
        with self.assertRaisesRegex(ValueError, "Unexpected bundle"):
            m.verify(self.args)
        extra.unlink()
        (output / "trust-record.bin").unlink()
        with self.assertRaisesRegex(ValueError, "Unexpected bundle"):
            m.verify(self.args)

    def test_changed_snapshot_and_codec_failure_leave_no_publish(self):
        with patch.object(m, "native_record", side_effect=subprocess.CalledProcessError(1, "codec")):
            self.assert_refused()
        self.assertEqual(list(Path(self.evidence.name).iterdir()), [])
        actual_native = m.native_record

        def mutate_input(*args):
            result = actual_native(*args)
            self.snapshot_path.write_bytes(b"\0" * m.maintenance.FLASH_SIZE)
            return result
        with patch.object(m, "native_record", side_effect=mutate_input):
            self.assert_refused("SHA256 mismatch")

    def test_changed_source_binding_refuses(self):
        self.binding_mock.side_effect = [self.fixture_binding, dict(self.fixture_binding, commit="a" * 40)]
        self.assert_refused("inputs changed")

    def test_source_gate_rejects_unregistered_changes_and_unverified_heads(self):
        for status, subject in ((" M tools/file", "u5-cota-trust-bootstrap-20261003 closeout"),
                                ("", "u5-cota-trust-bootstrap-20261003 checkpoint-wip"),
                                ("", "unverified commit"), ("", "other-task checkpoint")):
            responses = [subprocess.CompletedProcess([], 0, status)]
            if not status:
                responses += [subprocess.CompletedProcess([], 0, ""),
                              subprocess.CompletedProcess([], 0, "b" * 40),
                              subprocess.CompletedProcess([], 0, subject)]
            with self.subTest(status=status, subject=subject), \
                    patch.object(m.subprocess, "run", side_effect=responses), self.assertRaises(ValueError):
                REAL_SOURCE_BINDING()
    def test_source_gate_allows_only_registered_unrelated_diagnostic_change(self):
        responses = [
            subprocess.CompletedProcess([], 0, " M tools/Invoke-OpenOcd.ps1\n"),
            subprocess.CompletedProcess([], 0, ""),
            subprocess.CompletedProcess([], 0, "b" * 40),
            subprocess.CompletedProcess([], 0, "task checkpoint"),
        ]
        with patch.object(m, "checkpoint_proof", return_value={"marker": "checkpoint"}), \
                patch.object(m.subprocess, "run", side_effect=responses):
            binding = REAL_SOURCE_BINDING()
        self.assertFalse(binding["cleanWorktree"])
        self.assertTrue(binding["declaredInputsClean"])
        self.assertEqual(binding["allowedUnrelatedChanges"], ["tools/Invoke-OpenOcd.ps1"])

    def test_checkpoint_proof_requires_matching_task_commit_and_gates(self):
        task_id = "u5-cota-trust-bootstrap-20261003"
        commit = "a" * 40
        subject = f"{task_id} checkpoint"
        task = {"taskId": task_id, "profile": "u5-firmware", "status": "in-progress", "checkpoints": [{
            "marker": "checkpoint", "commit": commit, "taskOwnedDiffCleanAfterCommit": True,
            "gateStatus": {name: "passed" for name in ("quality", "host", "build", "review")}}]}
        valid = m.validate_checkpoint_proof(task_id, commit, subject, task)
        self.assertEqual(valid["marker"], "checkpoint")
        invalids = [
            (subject, dict(task, taskId="other")),
            (subject, dict(task, profile="s3-firmware")),
            (subject, dict(task, status="blocked")),
            (subject, dict(task, checkpoints=[dict(task["checkpoints"][0], commit="b" * 40)])),
            (subject, dict(task, checkpoints=[dict(task["checkpoints"][0], taskOwnedDiffCleanAfterCommit=False)])),
            (subject, dict(task, checkpoints=[dict(task["checkpoints"][0], gateStatus=dict(
                task["checkpoints"][0]["gateStatus"], build="pending"))])),
            (subject, dict(task, checkpoints=[dict(task["checkpoints"][0], gateStatus=dict(
                task["checkpoints"][0]["gateStatus"], build="not-passed yet"))])),
            (f"{task_id} checkpoint-wip", task),
            ("different-task checkpoint", task),
        ]
        for candidate_subject, candidate_task in invalids:
            with self.subTest(subject=candidate_subject), self.assertRaises(ValueError):
                m.validate_checkpoint_proof(task_id, commit, candidate_subject,
                                            candidate_task)

    def test_cli_refusal_is_nonzero_and_does_not_publish(self):
        command = [sys.executable, "-B", str(BOARD / "tools/cota_trust_bootstrap.py"), "prepare"]
        for field, value in vars(self.args).items():
            command += ["--" + field.replace("_", "-"), str(value)]
        command[command.index("--snapshot-sha256") + 1] = "0" * 64
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("First Trust preparation refused", result.stderr)
        self.assertFalse(Path(self.args.output).exists())

    def test_real_clean_head_cli_prepare_and_public_verify(self):
        if not CLEAN_HEAD_CLI:
            self.skipTest("Positive CLI source gate requires a verified clean checkpoint")
        command = [sys.executable, "-B", str(BOARD / "tools/cota_trust_bootstrap.py"), "prepare"]
        for field, value in vars(self.args).items():
            command += ["--" + field.replace("_", "-"), str(value)]
        result = subprocess.run(command, capture_output=True, text=True, check=True)
        prepared = json.loads(result.stdout)
        self.assertNotIn("syntheticAuthority", prepared["toolSource"])
        self.assertFalse(prepared["toolSource"]["cleanWorktree"])
        self.assertTrue(prepared["toolSource"]["declaredInputsClean"])
        self.assertEqual(prepared["toolSource"]["allowedUnrelatedChanges"],
                         ["tools/Invoke-OpenOcd.ps1"])
        self.assertEqual(len(prepared["toolSource"]["commit"]), 40)
        self.assertFalse(prepared["flashAuthorized"])
        command[3] = "verify"
        verified = subprocess.run(command, capture_output=True, text=True, check=True)
        self.assertEqual(json.loads(verified.stdout), prepared)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--codec", required=True)
    parser.add_argument("--clean-head-cli", action="store_true")
    args, remaining = parser.parse_known_args()
    CODEC = Path(args.codec).resolve(strict=True)
    CLEAN_HEAD_CLI = args.clean_head_cli
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)
