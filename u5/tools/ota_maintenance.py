"""Offline, snapshot-bound U5 maintenance packaging. Never accesses hardware.

This is a signing-root maintenance operation, not a coordinated OTA release.
Only a confirmed, quiescent factory-style slot layout is accepted. Historical
swap residue is deliberately left for explicit MCUboot-state review.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

BASE = 0x08000000
FLASH_SIZE = 0x200000
PRIMARY = 0x20000
SLOT_SIZE = 0xD0000
SECONDARY = 0xF0000
SCRATCH = 0x1C0000
PERSISTENT = 0x1D0000
TRAILER_SIZE = 104 * 3 * 16 + 80
MAGIC = bytes.fromhex("10002de15d29410b8d77679c110f1f8a")
ERASED_WORD = b"\xff" * 16


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def erased(data):
    return data == b"\xff" * len(data)


def public_der(key):
    return key.public_bytes(serialization.Encoding.DER,
                            serialization.PublicFormat.SubjectPublicKeyInfo)


def public_key(path):
    key = serialization.load_pem_public_key(Path(path).read_bytes())
    require(isinstance(key, ec.EllipticCurvePublicKey) and
            isinstance(key.curve, ec.SECP256R1), "Public key must be P-256")
    return key


def checked_file(path, expected_hash):
    data = Path(path).read_bytes()
    require(len(expected_hash) == 64 and sha(data) == expected_hash.lower(),
            f"SHA256 mismatch: {Path(path).name}")
    return data


def tlvs(data, offset, magic):
    require(offset + 4 <= len(data), "Truncated TLV header")
    actual, size = struct.unpack_from("<HH", data, offset)
    require(actual == magic and size >= 4 and offset + size <= len(data),
            "Invalid TLV bounds or magic")
    end = offset + size
    cursor = offset + 4
    values = {}
    while cursor < end:
        require(cursor + 4 <= end, "Truncated TLV entry")
        kind, reserved, length = struct.unpack_from("<BBH", data, cursor)
        cursor += 4
        require(reserved == 0 and length > 0 and cursor + length <= end,
                "Invalid TLV entry length/reserved byte")
        require(kind not in values, "Duplicate TLV entry")
        values[kind] = data[cursor:cursor + length]
        cursor += length
    return values, end


def image_info(slot, key):
    require(len(slot) == SLOT_SIZE, "Image must fill exactly one Primary slot")
    magic, load, header, protected, size, flags, major, minor, rev, build, pad = \
        struct.unpack_from("<IIHHIIBBHII", slot)
    require(magic == 0x96F3B83D and load == 0 and header == 0x200 and
            flags == 0 and pad == 0 and size >= 8,
            "Unsupported MCUboot image header")
    payload_end = header + size
    require(payload_end + protected + 4 <= SLOT_SIZE - TRAILER_SIZE,
            "Image overlaps MCUboot trailer")
    stack, reset = struct.unpack_from("<II", slot, header)
    require(0x20000000 <= stack <= 0x200C0000 and stack % 8 == 0 and
            reset & 1 and BASE + PRIMARY + header <= (reset & ~1) <
            BASE + PRIMARY + payload_end, "Invalid Primary vector table")
    protected_values, signed_end = tlvs(slot, payload_end, 0x6908)
    require(signed_end == payload_end + protected and
            set(protected_values) == {0x50} and len(protected_values[0x50]) == 4,
            "Expected exactly one protected security counter")
    values, end = tlvs(slot, signed_end, 0x6907)
    require(end <= SLOT_SIZE - TRAILER_SIZE and
            set(values) == {0x01, 0x10, 0x22}, "Unsupported signature TLVs")
    require(values[0x10] == hashlib.sha256(slot[:signed_end]).digest(),
            "Image digest mismatch")
    require(values[0x01] == hashlib.sha256(public_der(key)).digest(),
            "Image key hash mismatch")
    try:
        key.verify(values[0x22], slot[:signed_end], ec.ECDSA(hashes.SHA256()))
    except InvalidSignature as exc:
        raise ValueError("Image signature mismatch") from exc
    require(erased(slot[end:-TRAILER_SIZE]), "Unexpected bytes after signed image")
    return {"version": f"{major}.{minor}.{rev}+{build}",
            "securityCounter": struct.unpack("<I", protected_values[0x50])[0],
            "sha256": sha(slot), "keySha256": sha(public_der(key))}


def rollback_floor(snapshot):
    records = []
    for offset in (0x1D4000, 0x1D6000):
        page = snapshot[offset:offset + 0x2000]
        require(erased(page[16:]), "Unknown rollback page tail data")
        if erased(page[:16]):
            records.append(None)
            continue
        magic, counter, generation, crc = struct.unpack("<IIII", page[:16])
        require(magic == 0x52424B31 and zlib.crc32(page[:12]) == crc,
                "Corrupt rollback record; maintenance requires explicit recovery")
        records.append((counter, generation))
    valid = [record for record in records if record is not None]
    if not valid:
        return 0
    if len(valid) == 1:
        return valid[0][0]
    left, right = valid
    delta = (left[1] - right[1]) & 0xFFFFFFFF
    require(delta != 0x80000000 and (delta != 0 or left[0] == right[0]),
            "Ambiguous rollback generations")
    newer, older = (left, right) if delta < 0x80000000 else (right, left)
    require(newer[0] >= older[0], "Rollback counter decreased across generations")
    return newer[0]


def confirmed_pristine(slot):
    require(slot[-16:] == MAGIC and slot[-32:-16] == b"\x01" + b"\xff" * 15,
            "Primary is not confirmed with the expected trailer magic")
    require(erased(slot[-TRAILER_SIZE:-32]),
            "Swap status/residue requires explicit review before maintenance")


def preflight(snapshot, old_key):
    require(len(snapshot) == FLASH_SIZE, "Snapshot must contain the full 2 MiB Flash")
    old = image_info(snapshot[PRIMARY:SECONDARY], old_key)
    confirmed_pristine(snapshot[PRIMARY:SECONDARY])
    require(erased(snapshot[SECONDARY + SLOT_SIZE - TRAILER_SIZE:SCRATCH]),
            "Secondary swap request/residue is present")
    require(erased(snapshot[SCRATCH:PERSISTENT]), "Scratch is not quiescent")
    floor = rollback_floor(snapshot)
    require(old["securityCounter"] == floor,
            "Confirmed Primary counter differs from stored rollback floor")
    return {"snapshotSha256": sha(snapshot), "oldPrimary": old,
            "rollbackFloor": floor,
            "preservedSha256": sha(snapshot[SECONDARY:]),
            "limitation": "Snapshot content validation cannot prove capture origin or freshness"}


def elf_segments(data):
    require(len(data) >= 52 and data[:7] == b"\x7fELF\x01\x01\x01",
            "Expected ELF32 little-endian")
    fields = struct.unpack_from("<HHIIIIIHHHHHH", data, 16)
    kind, machine, version, _, phoff, _, _, ehsize, phsize, count, _, _, _ = fields
    require(kind == 2 and machine == 40 and version == 1 and ehsize == 52 and
            phsize == 32 and count > 0 and phoff >= 52 and
            phoff + count * 32 <= len(data), "Invalid ARM ELF program headers")
    result = []
    for index in range(count):
        ptype, offset, _, address, size, memsize, _, _ = \
            struct.unpack_from("<IIIIIIII", data, phoff + index * 32)
        if ptype != 1:
            continue
        require(size <= memsize and offset + size <= len(data), "Invalid ELF segment bounds")
        if size:
            result.append((address, data[offset:offset + size]))
    require(result, "ELF has no loadable bytes")
    return sorted(result)


def extract_flash(data, start, end):
    segments = elf_segments(data)
    require(segments[0][0] == start, "ELF starts at the wrong Flash address")
    cursor = start
    output = bytearray()
    for address, payload in segments:
        require(cursor <= address and address + len(payload) <= end,
                "ELF segment overlap or range violation")
        output.extend(b"\xff" * (address - cursor))
        output.extend(payload)
        cursor = address + len(payload)
    return bytes(output)


def combined_elf(boot, primary):
    require(8 <= len(boot) <= PRIMARY and len(primary) == SLOT_SIZE,
            "Invalid maintenance segment sizes")
    ident = b"\x7fELF\x01\x01\x01" + b"\0" * 9
    first = 0x1000
    second = (first + len(boot) + 0xFFF) & ~0xFFF
    header = ident + struct.pack("<HHIIIIIHHHHHH", 2, 40, 1, 0, 52, 0,
                                 0x05000000, 52, 32, 2, 0, 0, 0)
    headers = struct.pack("<IIIIIIII", 1, first, BASE, BASE, len(boot), len(boot), 5, 0x1000)
    headers += struct.pack("<IIIIIIII", 1, second, BASE + PRIMARY, BASE + PRIMARY,
                           SLOT_SIZE, SLOT_SIZE, 4, 0x1000)
    result = bytearray(header + headers)
    result.extend(b"\0" * (first - len(result)))
    result.extend(boot)
    result.extend(b"\0" * (second - len(result)))
    result.extend(primary)
    require(elf_segments(result) == [(BASE, boot), (BASE + PRIMARY, primary)],
            "Combined ELF failed exact segment validation")
    return bytes(result)


def package(args):
    snapshot = checked_file(args.snapshot, args.snapshot_sha256)
    report = preflight(snapshot, public_key(args.old_public_key))
    key_path = Path(args.signing_key).resolve(strict=True)
    repo = Path(__file__).resolve().parents[2]
    require(not key_path.is_relative_to(repo), "Private signing key must be outside repository")
    key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
    require(isinstance(key, ec.EllipticCurvePrivateKey) and
            isinstance(key.curve, ec.SECP256R1), "Signing key must be persistent external P-256")
    pub = key.public_key()
    app_elf = checked_file(args.app_elf, args.app_sha256)
    boot_elf = checked_file(args.boot_elf, args.boot_sha256)
    app = extract_flash(app_elf, BASE + PRIMARY + 0x200,
                        BASE + SECONDARY - TRAILER_SIZE)
    boot = extract_flash(boot_elf, BASE, BASE + PRIMARY)
    require(boot.count(public_der(pub)) == 1,
            "Bootloader must embed the selected signing public key exactly once")
    stack, reset = struct.unpack_from("<II", boot)
    require(0x20000000 <= stack <= 0x200C0000 and stack % 8 == 0 and
            reset & 1 and BASE <= (reset & ~1) < BASE + len(boot),
            "Invalid Bootloader vector table")
    output = Path(args.output).resolve()
    artifact_root = repo / "artifacts/u5"
    require(output.is_relative_to(artifact_root),
            "Output must be a new directory under artifacts/u5")
    require(not output.exists(), "Output directory already exists; use a new run directory")
    output.parent.mkdir(parents=True, exist_ok=True)
    # Publish the entire directory only after every check succeeds; failed runs
    # leave no apparent flashable output and never alter input artifacts.
    with tempfile.TemporaryDirectory(prefix=".maintenance-", dir=output.parent) as temporary:
        work = Path(temporary)
        raw = work / "payload.bin"
        signed = work / "primary.bin"
        raw.write_bytes(app)
        imgtool = Path(__file__).resolve().parents[1] / "third_party/mcuboot-2.4.0/scripts/imgtool.py"
        subprocess.run([sys.executable, str(imgtool), "sign", "--key", str(key_path),
                        "--align", "16", "--max-align", "16", "--max-sectors", "104",
                        "--version", args.version, "--security-counter", str(report["rollbackFloor"]),
                        "--header-size", "0x200", "--pad-header", "--slot-size", "0xD0000",
                        "--pad", "--confirm", str(raw), str(signed)], check=True)
        primary = signed.read_bytes()
        candidate = image_info(primary, pub)
        confirmed_pristine(primary)
        require(candidate["securityCounter"] == report["rollbackFloor"],
                "Maintenance must preserve the security counter")
        combined = combined_elf(boot, primary)
        expected = bytearray(snapshot)
        for address, data in elf_segments(combined):
            expected[address - BASE:address - BASE + len(data)] = data
        require(expected[SECONDARY:] == snapshot[SECONDARY:], "Protected Flash changed")
        report.update({"schemaVersion": 1, "kind": "u5-offline-maintenance-v1",
                       "candidate": candidate, "commit": args.commit,
                       "appElfSha256": sha(app_elf), "bootElfSha256": sha(boot_elf),
                       "combinedElfSha256": sha(combined),
                       "signingRootChanged": candidate["keySha256"] != report["oldPrimary"]["keySha256"],
                       "preservedAddressRange": ["0x080F0000", "0x08200000"],
                       "writeRanges": [[hex(BASE), hex(BASE + len(boot))],
                                       [hex(BASE + PRIMARY), hex(BASE + SECONDARY)]],
                       "hardwareExecuted": False, "flashAuthorized": False,
                       "deploymentGate": "Fresh authoritative snapshot, verified clean build provenance, "
                       "reviewed signing-root migration and segment-only HIL plan required; "
                       "key presence alone does not establish Bootloader behavior"})
        publish = work / "bundle"
        publish.mkdir()
        (publish / "maintenance.elf").write_bytes(combined)
        (publish / "manifest.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        publish.rename(output)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("snapshot", "snapshot-sha256", "old-public-key", "signing-key",
                 "app-elf", "app-sha256", "boot-elf", "boot-sha256", "version", "commit", "output"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    try:
        report = package(args)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"Maintenance packaging refused: {exc}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
