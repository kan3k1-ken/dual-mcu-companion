"""Independent cryptography interoperability and authenticated completeness tests."""

import argparse
import base64
import hashlib
import json
from pathlib import Path
import struct
import sys
import types
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / ".codex/workspaces/s3"))
import cota_storage_snapshot as snapshot
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

MAC = bytes.fromhex("020000000001")
VERSION = "test123"
KEY = ec.derive_private_key(1, ec.SECP256R1())  # Public test-only scalar, never a device recipient.
ARGS = None


def envelope():
    peer = ec.derive_private_key(17, ec.SECP256R1())
    header = bytearray(192)
    header[:8] = b"COTASNP1"
    struct.pack_into("<IIII", header, 8, 0x1000000, 4096, 2, 0)
    header[24:30] = MAC
    header[32:97] = snapshot.public_point(peer)
    header[97:129] = bytes(range(32))
    header[129:137] = b"nonce123"
    header[137:169] = hashlib.sha256(snapshot.public_point(KEY)).digest()
    header[169:176] = VERSION.encode()
    shared = peer.exchange(ec.ECDH(), KEY.public_key())
    aes = AESGCM(HKDF(algorithm=hashes.SHA256(), length=32, salt=bytes(header[97:129]),
                     info=snapshot.INFO).derive(shared))

    def frame(index, data):
        prefix = struct.pack("<IIII", index, index * 4096, len(data), int(not data))
        return prefix + aes.encrypt(bytes(header[129:137]) + index.to_bytes(4, "big"), data,
                                    hashlib.sha256(header).digest() + prefix)
    return bytes(header), frame


class SnapshotTests(unittest.TestCase):
    def decoder(self):
        return snapshot.Decoder(KEY, MAC, VERSION)

    def test_real_sdk_complete_interoperation(self):
        decoder = self.decoder()
        with ARGS.sdk_wire.open("rb") as stream:
            for line in stream:
                decoder.accept_line(line)
        result = decoder.result()
        self.assertEqual(decoder.index, 4096)
        self.assertEqual(len(result), 0x1000000)
        # Independent address pattern across all data, including final key-range block.
        for address in range(0, len(result), 4096):
            expected = bytes(((x * 37) ^ (x >> 13)) & 255 for x in range(address, address + 4096))
            self.assertEqual(result[address:address + 4096], expected)

    def test_missing_authenticated_end_and_truncation(self):
        header, make = envelope()
        decoder = self.decoder()
        decoder.accept_header(header)
        decoder.accept_frame(make(0, b"x" * 4096))
        with self.assertRaises(ValueError):
            decoder.result()
        for cut in (1, 16, 17, 31, 4096, 4127):
            with self.subTest(cut=cut), self.assertRaises(Exception):
                decoder.accept_frame(make(1, b"y" * 4096)[:cut])

    def test_authenticated_full_and_empty_end(self):
        header, make = envelope()
        decoder = self.decoder()
        decoder.accept_header(header)
        for index in range(4096):
            decoder.accept_frame(make(index, bytes([index % 251]) * 4096))
        with self.assertRaises(ValueError):
            decoder.result()
        decoder.accept_frame(make(4096, b""))
        self.assertEqual(len(decoder.result()), 0x1000000)
        with self.assertRaises(ValueError):
            decoder.accept_frame(make(4096, b""))

    def test_tampered_header_and_recipient_device_identity(self):
        header, _ = envelope()
        for position in (0, 8, 12, 16, 20, 24, 30, 32, 137, 169, 191):
            with self.subTest(position=position), self.assertRaises(Exception):
                damaged = bytearray(header)
                damaged[position] ^= 1
                self.decoder().accept_header(bytes(damaged))
        for key, mac, version in ((ec.derive_private_key(2, ec.SECP256R1()), MAC, VERSION),
                                  (KEY, b"\0" * 6, VERSION), (KEY, MAC, "wrong00")):
            with self.assertRaises(ValueError):
                snapshot.Decoder(key, mac, version).accept_header(header)

    def test_header_hash_binds_salt_nonce_and_point(self):
        header, make = envelope()
        for position in (33, 97, 128, 129, 136):
            with self.subTest(position=position), self.assertRaises(Exception):
                damaged = bytearray(header)
                damaged[position] ^= 1
                decoder = self.decoder()
                decoder.accept_header(bytes(damaged))
                decoder.accept_frame(make(0, b"a" * 4096))

    def test_invalid_point(self):
        header, _ = envelope()
        damaged = bytearray(header)
        damaged[32:97] = b"\x04" + b"\0" * 64
        with self.assertRaises(ValueError):
            self.decoder().accept_header(bytes(damaged))

    def test_reorder_duplicate_missing_and_early_end(self):
        header, make = envelope()
        for index, payload in ((1, b"a" * 4096), (4096, b""), (0, b""), (0, b"a" * 4095)):
            decoder = self.decoder()
            decoder.accept_header(header)
            with self.assertRaises(ValueError):
                decoder.accept_frame(make(index, payload))
        decoder = self.decoder()
        decoder.accept_header(header)
        frame = make(0, b"a" * 4096)
        decoder.accept_frame(frame)
        with self.assertRaises(ValueError):
            decoder.accept_frame(frame)
        with self.assertRaises(ValueError):
            decoder.accept_header(header)

    def test_ciphertext_tag_and_aad_tamper(self):
        header, make = envelope()
        for position in (0, 4, 8, 12, 16, 4100, 4111, 4127):
            decoder = self.decoder()
            decoder.accept_header(header)
            frame = bytearray(make(0, b"a" * 4096))
            frame[position] ^= 1
            with self.subTest(position=position), self.assertRaises(Exception):
                decoder.accept_frame(bytes(frame))
            self.assertEqual(len(decoder.raw), 0)

    def test_wire_bounds_and_unknown_records(self):
        for line in (b"COTASNAP X abc", b"COTASNAP H ???", b"COTASNAP H " + b"a" * 5600,
                     b"COTASNAP F " + base64.b64encode(b"\0" * 32)):
            with self.assertRaises(Exception):
                self.decoder().accept_line(line)

    def test_dpapi_persisted_protection_tamper_and_no_overwrite(self):
        directory = ARGS.output_root
        self.assertTrue(directory.is_dir())
        data = b"SYNTHETIC-SECRET-FLASH-BYTES" + bytes(range(256)) * 16
        row = snapshot.save_protected(directory, "synthetic.dpapi", data, "test")
        self.assertTrue(row["persistedRoundtripVerified"])
        path = directory / "synthetic.dpapi"
        self.assertNotIn(data[:26], path.read_bytes())
        with self.assertRaises(FileExistsError):
            snapshot.save_protected(directory, "synthetic.dpapi", data, "test")
        protected = bytearray(path.read_bytes())
        protected[-1] ^= 1
        bad = directory / "damaged.dpapi"
        bad.write_bytes(protected)
        with self.assertRaises(ValueError):
            snapshot.load_protected(bad, "test", len(data))
        with self.assertRaises(ValueError):
            snapshot.load_protected(path, "wrong-purpose", len(data))

    def test_preflight_public_security_and_cleanup_without_hardware(self):
        baseline = {"chip_id": 0x00000000, "flags": 4, "flash_crypt_cnt": 0,
                    "parsed_flags": ["FLASH_CRYPT_CNT=0", "SECURE_DOWNLOAD"],
                    "secure_download_mode": True, "stub": False}
        sdk = types.ModuleType("esptool")
        sdk.__version__ = "4.11.0"
        targets = types.ModuleType("esptool.targets")
        target = types.ModuleType("esptool.targets.esp32s3")

        def directory(path, name=None):
            path.mkdir(parents=True, exist_ok=True)
            return path

        for failure in (None, "construct", "connect", "security", "reset", "close"):
            with self.subTest(failure=failure):
                output = ARGS.output_root / ("preflight-" + (failure or "success"))
                port = Mock(is_open=True)
                port.close.side_effect = lambda: setattr(port, "is_open", False)
                if failure == "close":
                    port.close.side_effect = RuntimeError("synthetic close failure")
                rom = Mock(_port=port)
                rom.secure_download_mode = True
                rom.IS_STUB = False
                rom.get_security_info.return_value = {"flags": 0, "flash_crypt_cnt": 0} \
                    if failure == "security" else baseline
                if failure == "connect":
                    rom.connect.side_effect = RuntimeError("synthetic connect failure")
                if failure == "reset":
                    rom.hard_reset.side_effect = RuntimeError("synthetic reset failure")
                target.ESP32S3ROM = Mock(return_value=rom, side_effect=RuntimeError("synthetic constructor failure")
                                       if failure == "construct" else None)
                with patch.dict(sys.modules, {"esptool": sdk, "esptool.targets": targets,
                                              "esptool.targets.esp32s3": target}), \
                        patch.dict(snapshot.os.environ, {"EMBEDDED_TASK_ID": snapshot.TASK}), \
                        patch.object(snapshot, "task_directory", side_effect=directory), \
                        patch.object(snapshot, "read_expected_security", return_value=baseline), \
                        patch.object(snapshot, "task_access_control"):
                    if failure is None:
                        snapshot.preflight(output)
                    else:
                        with self.assertRaises(ValueError):
                            snapshot.preflight(output)
                summary = snapshot.json.loads((output / "summary.json").read_text())
                self.assertEqual(summary["status"] == "passed-flags4-secure-download", failure is None)
                self.assertFalse(summary["romFlashReads"] or summary["flashWrites"] or summary["efuseWrites"])
                self.assertEqual(summary["resetToApplication"], failure not in ("construct", "reset"))
                self.assertEqual(summary["serialSafelyClosed"], failure not in ("construct", "close"))
                if failure != "construct":
                    rom.hard_reset.assert_called_once()
                    port.close.assert_called_once()
                for call in rom.get_security_info.call_args_list:
                    self.assertEqual(call.kwargs, {"cache": False})
                rom.read_flash.assert_not_called()
                rom.write_flash.assert_not_called()
                rom.run_stub.assert_not_called()

    def test_capture_security_after_and_failure_cleanup_without_hardware(self):
        commit = snapshot.SOURCE_COMMIT
        image = bytearray(4096)
        image[0] = 0xE9
        struct.pack_into("<II", image, 32, 0xABCD5432, 2)
        image[48:55] = commit[:7].encode()
        image_path = ARGS.output_root / "synthetic-app.bin"
        image_path.write_bytes(image)
        baseline = {"chip_id": 0x00000000, "flags": 4, "flash_crypt_cnt": 0,
                    "parsed_flags": ["FLASH_CRYPT_CNT=0", "SECURE_DOWNLOAD"],
                    "secure_download_mode": True, "stub": False}
        sdk = types.ModuleType("esptool")
        sdk.__version__ = "4.11.0"
        targets = types.ModuleType("esptool.targets")
        target = types.ModuleType("esptool.targets.esp32s3")

        def directory(path, name=None):
            path.mkdir(parents=True, exist_ok=True)
            return path

        evidence = ARGS.output_root / "capture-evidence"
        (evidence / "write-r1").mkdir(parents=True)
        (evidence / "write-r1" / "summary.json").write_text(json.dumps({
            "status": "passed-single-app-only-rom-write",
            "writeAddress": hex(snapshot.APP_ADDRESS),
            "writeEndExclusive": hex(snapshot.WRITE_END),
            "imageSha256": snapshot.WRITE_IMAGE_SHA256,
            "writeCalls": 1,
            "flashWrites": 1,
        }) + "\n", encoding="utf-8")
        synthetic_image = bytes(image)

        def read_json(path):
            if Path(path).name == "summary.json":
                return {
                    "status": "passed-single-app-only-rom-write",
                    "writeAddress": hex(snapshot.APP_ADDRESS),
                    "writeEndExclusive": hex(snapshot.WRITE_END),
                    "imageSha256": snapshot.WRITE_IMAGE_SHA256,
                    "writeCalls": 1,
                    "flashWrites": 1,
                }
            return {"securityInfo": baseline}

        for failure in (None, "compare", "security-after", "connect", "reset", "reset-after", "close"):
            with self.subTest(failure=failure):
                output = ARGS.output_root / (failure or "success")
                port = Mock(is_open=True, in_waiting=100)
                port.read.return_value = b"COTASNAP H AAAA\nCOTA SNAPSHOT result=1 frames=4096 covered_bytes=16777216\n"
                port.close.side_effect = lambda: setattr(port, "is_open", False)
                if failure == "close":
                    port.close.side_effect = RuntimeError("synthetic close failure")
                rom = Mock(_port=port)
                rom.secure_download_mode = True
                rom.IS_STUB = False
                rom.get_security_info.side_effect = [baseline, {"flags": 0, "flash_crypt_cnt": 0}
                                                     if failure == "security-after" else baseline]
                if failure == "connect":
                    rom.connect.side_effect = RuntimeError("synthetic connect failure")
                if failure == "reset":
                    rom.hard_reset.side_effect = RuntimeError("synthetic reset failure")
                if failure == "reset-after":
                    rom.hard_reset.side_effect = [None, RuntimeError("synthetic final reset failure"),
                                                 RuntimeError("synthetic cleanup reset failure")]
                target.ESP32S3ROM = Mock(return_value=rom)
                decoder = Mock(complete=True, index=4096, header=b"synthetic-header")
                decoder.raw = bytearray(b"synthetic-only")
                decoder.result.return_value = decoder.raw
                with patch.dict(sys.modules, {"esptool": sdk, "esptool.targets": targets,
                                              "esptool.targets.esp32s3": target}), \
                        patch.dict(snapshot.os.environ, {"EMBEDDED_TASK_ID": snapshot.TASK}), \
                        patch.object(snapshot, "task_directory", side_effect=directory), \
                        patch.object(snapshot, "EVIDENCE", evidence), \
                        patch.object(snapshot, "load_recipient", return_value=KEY), \
                        patch.object(snapshot, "validate_write_image", return_value=synthetic_image), \
                        patch.object(snapshot, "previous_app", return_value=(b"synthetic-prior", 4096)), \
                        patch.object(snapshot, "read_json", side_effect=read_json), \
                        patch.object(Path, "read_text", return_value="MAC: 14:c1:9f:2d:7e:68"), \
                        patch.object(snapshot, "Decoder", return_value=decoder), \
                        patch.object(snapshot, "verify_storage", return_value=({}, [])), \
                        patch.object(snapshot, "compare", side_effect=ValueError("COMPARE_FAILED")
                                     if failure == "compare" else None), \
                        patch.object(snapshot, "save_protected", return_value={"synthetic": True}), \
                        patch.object(snapshot, "task_access_control"):
                    if failure is None:
                        snapshot.capture(output, ARGS.output_root, image_path, commit)
                    else:
                        with self.assertRaises(ValueError):
                            snapshot.capture(output, ARGS.output_root, image_path, commit)
                summary = snapshot.json.loads((output / "summary.json").read_text())
                self.assertEqual(summary["status"] == "passed-exact-app-write-storage-preservation", failure is None)
                self.assertTrue((output / "public.log").exists())
                self.assertFalse(summary["romFlashReads"] or summary["flashWrites"] or summary["efuseWrites"])
                self.assertEqual(summary["serialSafelyClosed"], failure != "close")
                self.assertEqual(summary["resetToApplication"], failure not in ("reset", "reset-after"))
                rom.hard_reset.assert_called()
                port.close.assert_called_once()
                for call in rom.get_security_info.call_args_list:
                    self.assertEqual(call.kwargs, {"cache": False})
                if failure is None:
                    self.assertEqual(summary["securityAfter"], baseline)
                    self.assertEqual(rom.get_security_info.call_count, 2)
                if failure not in ("connect", "reset"):
                    self.assertFalse(any(decoder.raw))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdk-wire", required=True, type=Path)
    parser.add_argument("--output-root", required=True, type=Path)
    ARGS = parser.parse_args()
    # Test-only isolated ACL: no production recipient or storage is opened.
    snapshot.task_access_control(ARGS.output_root, create=True)
    # The test directory is created by the ACL routine, so the test must reuse it.
    unittest.main(argv=[sys.argv[0]], verbosity=2)
