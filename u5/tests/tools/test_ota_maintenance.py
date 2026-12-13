"""Offline fixtures: actual pinned imgtool signatures, no hardware or production keys."""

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
SPEC = importlib.util.spec_from_file_location("maintenance", BOARD / "tools/ota_maintenance.py")
m = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(m)


def fixture_elf(address, payload):
    # Deliberately independent of the production ELF writer.
    ident = b"\x7fELF\x01\x01\x01" + b"\0" * 9
    header = ident + struct.pack("<HHIIIIIHHHHHH", 2, 40, 1, address, 52, 0,
                                 0x05000000, 52, 32, 1, 0, 0, 0)
    program = struct.pack("<IIIIIIII", 1, 0x1000, address, address,
                          len(payload), len(payload), 5, 0x1000)
    return (header + program).ljust(0x1000, b"\0") + payload


def record(counter, generation):
    body = struct.pack("<III", 0x52424B31, counter, generation)
    return body + struct.pack("<I", zlib.crc32(body))


class MaintenanceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="u5-maintenance-fixtures-")
        cls.root = Path(cls.temporary.name)
        cls.old = ec.generate_private_key(ec.SECP256R1())
        cls.new = ec.generate_private_key(ec.SECP256R1())
        for name, key in (("old", cls.old), ("new", cls.new)):
            (cls.root / f"{name}.pem").write_bytes(key.private_bytes(
                serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                serialization.NoEncryption()))
            (cls.root / f"{name}-public.pem").write_bytes(key.public_key().public_bytes(
                serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        cls.payload = struct.pack("<II", 0x200C0000, 0x08020209) + b"\x00\xbf" * 128
        (cls.root / "payload.bin").write_bytes(cls.payload)
        subprocess.run([sys.executable, str(BOARD / "third_party/mcuboot-2.4.0/scripts/imgtool.py"),
                        "sign", "--key", str(cls.root / "old.pem"), "--align", "16",
                        "--max-align", "16", "--max-sectors", "104", "--version", "1.0.0+22",
                        "--security-counter", "22", "--header-size", "0x200", "--pad-header",
                        "--slot-size", "0xD0000", "--pad", "--confirm",
                        str(cls.root / "payload.bin"), str(cls.root / "old.bin")],
                       check=True, capture_output=True)
        cls.slot = (cls.root / "old.bin").read_bytes()
        cls.snapshot = bytearray(b"\xff" * m.FLASH_SIZE)
        cls.snapshot[m.PRIMARY:m.SECONDARY] = cls.slot
        cls.snapshot[0x1D4000:0x1D4010] = record(22, 7)
        # Preserve real-looking unrelated data and an inactive secondary payload.
        for offset in (m.SECONDARY, 0x1D0000, 0x1D8000, 0x1FC000):
            cls.snapshot[offset:offset + 64] = bytes(range(64))
        cls.app_elf = fixture_elf(0x08020200, cls.payload)
        cls.boot = struct.pack("<II", 0x200C0000, 0x08000009) + b"\x00\xbf" * 128
        cls.boot += m.public_der(cls.new.public_key())
        cls.boot_elf = fixture_elf(m.BASE, cls.boot)

    @classmethod
    def tearDownClass(cls):
        cls.temporary.cleanup()

    def setUp(self):
        self.work = Path(tempfile.mkdtemp(dir=self.root))
        # Output stays in task-owned evidence; private test keys remain external.
        self.output_root = tempfile.TemporaryDirectory(
            prefix="fixture-", dir=BOARD.parent / "artifacts/u5/ota-maintenance-preflight-20260912")
        self.addCleanup(self.output_root.cleanup)
        for name, data in (("snapshot.bin", self.snapshot), ("app.elf", self.app_elf),
                           ("boot.elf", self.boot_elf)):
            (self.work / name).write_bytes(data)
        self.args = argparse.Namespace(snapshot=str(self.work / "snapshot.bin"),
            snapshot_sha256=m.sha(self.snapshot), old_public_key=str(self.root / "old-public.pem"),
            signing_key=str(self.root / "new.pem"), app_elf=str(self.work / "app.elf"),
            app_sha256=m.sha(self.app_elf), boot_elf=str(self.work / "boot.elf"),
            boot_sha256=m.sha(self.boot_elf), version="1.0.0+23", commit="fixture-not-hil",
            output=str(Path(self.output_root.name) / "bundle"))

    def test_real_imgtool_package_preserves_every_non_target_byte(self):
        before = bytes(self.snapshot)
        report = m.package(self.args)
        bundle = Path(self.args.output)
        combined = (bundle / "maintenance.elf").read_bytes()
        segments = m.elf_segments(combined)
        self.assertEqual([address for address, _ in segments], [0x08000000, 0x08020000])
        after = bytearray(before)
        for address, data in segments:
            after[address - m.BASE:address - m.BASE + len(data)] = data
        self.assertEqual(after[m.SECONDARY:], before[m.SECONDARY:])
        self.assertEqual(Path(self.args.snapshot).read_bytes(), before)
        self.assertEqual(report["rollbackFloor"], 22)
        self.assertEqual(report["candidate"]["securityCounter"], 22)
        self.assertTrue(report["signingRootChanged"])
        self.assertFalse(report["flashAuthorized"])
        self.assertFalse(report["hardwareExecuted"])
        self.assertEqual(json.loads((bundle / "manifest.json").read_text()), report)
        # Independent binutils parses the hand-built ELF, including exact ranges.
        readelf = Path(os.environ["STM32_CUBE_CLT_ROOT"]) / "GNU-tools-for-STM32/bin/arm-none-eabi-readelf.exe" if os.environ.get("STM32_CUBE_CLT_ROOT") else Path(shutil.which("arm-none-eabi-readelf") or "arm-none-eabi-readelf")
        if readelf.is_file():
            result = subprocess.run([str(readelf), "-lW", str(bundle / "maintenance.elf")],
                                    check=True, capture_output=True, text=True)
            loads = [line for line in result.stdout.splitlines() if line.strip().startswith("LOAD")]
            self.assertEqual(len(loads), 2)
            self.assertIn("0x08020000 0x08020000 0xd0000 0xd0000", loads[1])

    def test_missing_snapshot_has_no_output(self):
        Path(self.args.snapshot).unlink()
        with self.assertRaises(OSError):
            m.package(self.args)
        self.assertFalse(Path(self.args.output).exists())

    def test_input_hashes_reject_tampering_without_output(self):
        for field in ("snapshot_sha256", "app_sha256", "boot_sha256"):
            with self.subTest(field=field):
                args = copy.copy(self.args)
                setattr(args, field, "00" * 32)
                with self.assertRaisesRegex(ValueError, "SHA256 mismatch"):
                    m.package(args)
                self.assertFalse(Path(args.output).exists())

    def test_corruption_and_pending_swap_rejected(self):
        cases = {"payload": m.PRIMARY + 0x220, "counter": 0x1D4000 + 12,
                 "primary_status": m.SECONDARY - m.TRAILER_SIZE,
                 "primary_confirm": m.SECONDARY - 32,
                 "secondary_request": m.SCRATCH - 16, "scratch": m.SCRATCH,
                 "rollback_tail": 0x1D4020}
        for name, offset in cases.items():
            with self.subTest(case=name):
                snapshot = bytearray(self.snapshot)
                snapshot[offset] ^= 1
                with self.assertRaises(ValueError):
                    m.preflight(snapshot, self.old.public_key())
        with self.assertRaisesRegex(ValueError, "full 2 MiB"):
            m.preflight(self.snapshot[:-1], self.old.public_key())

    def test_rollback_ambiguity_and_floor_mismatch(self):
        for counter, generation in ((23, 7), (22, 7 + 0x80000000), (21, 8), (23, 8)):
            with self.subTest(counter=counter, generation=generation):
                snapshot = bytearray(self.snapshot)
                snapshot[0x1D6000:0x1D6010] = record(counter, generation)
                with self.assertRaises(ValueError):
                    m.preflight(snapshot, self.old.public_key())

    def test_generation_wrap_and_erased_floor(self):
        snapshot = bytearray(self.snapshot)
        snapshot[0x1D4000:0x1D4010] = record(21, 0xFFFFFFFF)
        snapshot[0x1D6000:0x1D6010] = record(22, 0)
        self.assertEqual(m.rollback_floor(snapshot), 22)
        snapshot[0x1D4000:0x1D4010] = b"\xff" * 16
        snapshot[0x1D6000:0x1D6010] = b"\xff" * 16
        self.assertEqual(m.rollback_floor(snapshot), 0)

    def test_wrong_old_key_rejected(self):
        with self.assertRaisesRegex(ValueError, "key hash mismatch"):
            m.preflight(self.snapshot, self.new.public_key())

    def test_bootloader_key_mismatch_rejected(self):
        self.args.signing_key = str(self.root / "old.pem")
        with self.assertRaisesRegex(ValueError, "embed the selected"):
            m.package(self.args)
        self.assertFalse(Path(self.args.output).exists())

    def test_wrong_app_address_and_elf_bounds_rejected(self):
        for data in (fixture_elf(m.BASE, self.payload), self.app_elf[:-1],
                     fixture_elf(0x081D0000, self.payload)):
            with self.subTest(sha=m.sha(data)):
                Path(self.args.app_elf).write_bytes(data)
                self.args.app_sha256 = m.sha(data)
                with self.assertRaises(ValueError):
                    m.package(self.args)
                self.assertFalse(Path(self.args.output).exists())

    def test_wrong_boot_vector_rejected(self):
        data = fixture_elf(m.BASE, b"\0" * 8 + self.boot[8:])
        Path(self.args.boot_elf).write_bytes(data)
        self.args.boot_sha256 = m.sha(data)
        with self.assertRaisesRegex(ValueError, "Bootloader vector"):
            m.package(self.args)

    def test_invalid_tlv_bounds_and_duplicates_rejected(self):
        for data in (b"\x08\x69\xff\xff", b"\x08\x69\x05\x00\x01",
                     b"\x08\x69\x0e\x00" + b"\x50\x00\x01\x00\0" * 2):
            with self.subTest(data=data), self.assertRaises(ValueError):
                m.tlvs(data, 0, 0x6908)

    def test_signer_failure_leaves_no_published_bundle(self):
        with patch.object(m.subprocess, "run", side_effect=subprocess.CalledProcessError(1, "imgtool")):
            with self.assertRaises(subprocess.CalledProcessError):
                m.package(self.args)
        self.assertFalse(Path(self.args.output).exists())
        self.assertEqual(list(Path(self.output_root.name).iterdir()), [])

    def test_output_cannot_overwrite_inputs_or_leave_evidence_root(self):
        for output in (str(self.work), str(self.work / "outside"), self.output_root.name):
            with self.subTest(output=output):
                self.args.output = output
                with self.assertRaises(ValueError):
                    m.package(self.args)

    def test_bad_candidate_vectors_cannot_publish_bundle(self):
        data = fixture_elf(0x08020200, b"\0" * 8 + self.payload[8:])
        Path(self.args.app_elf).write_bytes(data)
        self.args.app_sha256 = m.sha(data)
        with self.assertRaisesRegex(ValueError, "Primary vector"):
            m.package(self.args)
        self.assertFalse(Path(self.args.output).exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
