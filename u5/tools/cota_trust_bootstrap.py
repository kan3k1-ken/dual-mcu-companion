"""Offline first-Trust preparation, not commissioning or a hardware runner."""

import argparse
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec

import ota_maintenance as maintenance

BOARD = Path(__file__).resolve().parents[1]
EVIDENCE = BOARD.parent / "artifacts/u5"
SOURCE_FILES = (
    "tools/cota_trust_bootstrap.py", "tools/cota_trust_codec.c", "tools/Build-CotaTrustCodec.ps1",
    "tools/New-CotaTrustBootstrap.ps1", "tools/Initialize-McubootTools.ps1",
    "tools/requirements-mcuboot-imgtool.txt",
    "tools/Test-CotaTrustBootstrap.ps1", "tests/tools/test_cota_trust_bootstrap.py",
    "tools/ota_maintenance.py", "app/u5_cota_trust_policy.c",
    "app/u5_cota_trust_policy.h", "app/u5_cota_crypto.c",
    "app/u5_cota_crypto.h", "app/u5_cota_package.h", "app/u5_ota_partitions.h",
)
ALLOWED_UNRELATED_CHANGES = {"tools/Invoke-OpenOcd.ps1"}
ARTIFACT_NAMES = {"trust-record.bin", "trust-snapshot.cbor", "trust-bootstrap.elf", "manifest.json"}
require = maintenance.require
sha = maintenance.sha


def checked(path, expected_hash):
    require(re.fullmatch(r"[0-9a-fA-F]{64}", expected_hash or "") is not None,
            "Expected an explicit SHA256 pin")
    return maintenance.checked_file(path, expected_hash)


def decode_public_key(encoded):
    if encoded.startswith(b"-----BEGIN PUBLIC KEY-----"):
        key = serialization.load_pem_public_key(encoded)
    elif len(encoded) == 65 and encoded[0] == 4:
        key = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), encoded)
    else:
        key = serialization.load_der_public_key(encoded)
    require(isinstance(key, ec.EllipticCurvePublicKey) and
            isinstance(key.curve, ec.SECP256R1), "Public key must be P-256")
    return key


def validate_checkpoint_proof(task_id, commit, subject, task):
    require(isinstance(subject, str) and task_id in subject and
            re.search(r"\b(checkpoint|closeout)\b", subject) and
            "checkpoint-wip" not in subject,
            "Verified checkpoint HEAD must name this task and its checkpoint/closeout marker")
    require(isinstance(task, dict), "Lane task package must be a JSON object")
    require(task.get("taskId") == task_id and task.get("profile") == "u5-firmware" and
            task.get("status") in ("in-progress", "verification-pending", "completed"),
            "Task package identity mismatch")
    entries = task.get("checkpoints", [])
    require(isinstance(entries, list), "Task checkpoint history must be a list")
    checkpoints = [entry for entry in entries if isinstance(entry, dict) and
                   entry.get("marker") == "checkpoint" and entry.get("commit") == commit and
                   entry.get("taskOwnedDiffCleanAfterCommit") is True]
    closeout = task.get("closeout", {})
    require(isinstance(closeout, dict), "Task closeout evidence must be an object")
    if checkpoints:
        proof = checkpoints[-1]
        marker = "checkpoint"
        gates = proof.get("gateStatus", {})
    elif closeout.get("commit") == commit and closeout.get("taskOwnedDiffCleanAfterCommit") is True:
        proof = closeout
        marker = "closeout"
        gates = task.get("gateStatus", {})
    else:
        raise ValueError("HEAD is not the task's recorded verified checkpoint or closeout")
    require(isinstance(gates, dict), f"Verified {marker} gate evidence must be an object")
    for name in ("quality", "host", "build", "review"):
        value = gates.get(name)
        accepted = isinstance(value, str) and (
            value.strip().lower() == "passed" or value.strip().lower().startswith(("passed:", "passed-"))
        )
        require(accepted,
                f"Verified {marker} lacks a passed {name} gate")
    return {"taskId": task_id, "marker": marker, "commit": commit,
            "gateStatus": {name: gates[name] for name in ("quality", "host", "build", "review")}}


def checkpoint_proof(commit, subject):
    match = re.match(r"^(u5-[A-Za-z0-9._-]+) (checkpoint|closeout)(?=:|\s|$)", subject)
    require(match is not None, "HEAD must name its U5 task and verified checkpoint/closeout marker")
    task_id = match.group(1)
    task = json.loads((BOARD.parent / ".codex/workspaces/u5/tasks" / f"{task_id}.json").read_text(
        encoding="utf-8"))
    return validate_checkpoint_proof(task_id, commit, subject, task)


def source_binding():
    def git(*args):
        return subprocess.run(["git", "-C", str(BOARD), *args], capture_output=True,
                              text=True)
    status = git("status", "--porcelain", "--untracked-files=all")
    require(status.returncode == 0, "Cannot inspect U5 worktree state")
    dirty_paths = [line[3:] for line in status.stdout.splitlines() if len(line) >= 4]
    require(set(dirty_paths) <= ALLOWED_UNRELATED_CHANGES,
            "U5 worktree has unregistered changes")
    source_diff = git("diff", "--quiet", "HEAD", "--", *SOURCE_FILES)
    require(source_diff.returncode == 0,
            "A declared Trust source input differs from the verified HEAD")
    commit = git("rev-parse", "HEAD")
    subject = git("log", "-1", "--format=%s")
    require(commit.returncode == 0 and subject.returncode == 0,
            "Cannot resolve verified U5 HEAD")
    commit = commit.stdout.strip()
    subject = subject.stdout.strip()
    require(re.fullmatch(r"[0-9a-f]{40}", commit) is not None,
            "Cannot resolve a full U5 commit hash")
    proof = checkpoint_proof(commit, subject)
    return {"commit": commit, "cleanWorktree": not dirty_paths,
            "declaredInputsClean": True, "allowedUnrelatedChanges": dirty_paths,
            "taskProof": proof,
            "files": {name: sha((BOARD / name).read_bytes()) for name in SOURCE_FILES}}


def single_record_elf(address, record):
    ident = b"\x7fELF\x01\x01\x01" + b"\0" * 9
    header = ident + struct.pack("<HHIIIIIHHHHHH", 2, 40, 1, 0, 52, 0,
                                 0x05000000, 52, 32, 1, 0, 0, 0)
    program = struct.pack("<IIIIIIII", 1, 0x1000, address, address,
                          len(record), len(record), 4, 0x1000)
    data = (header + program).ljust(0x1000, b"\0") + record
    require(maintenance.elf_segments(data) == [(address, record)], "ELF write bounds mismatch")
    return data


def native_record(codec, point):
    with tempfile.TemporaryDirectory(prefix="u5-trust-codec-") as temporary:
        root = Path(temporary)
        key_file, record_file, snapshot_file = (root / name for name in
                                               ("point.bin", "record.bin", "snapshot.cbor"))
        key_file.write_bytes(point)
        command = [str(codec), "encode", str(key_file), str(record_file), str(snapshot_file)]
        result = subprocess.run(command, check=True, capture_output=True, text=True)
        layout = json.loads(result.stdout)
        command[1] = "check"
        checked_result = subprocess.run(command, check=True, capture_output=True, text=True)
        require(json.loads(checked_result.stdout) == layout, "Codec readback layout mismatch")
        return record_file.read_bytes(), snapshot_file.read_bytes(), layout


def contents(args):
    binding = source_binding()
    snapshot = checked(args.snapshot, args.snapshot_sha256)
    boot_encoded = checked(args.boot_public_key, args.boot_public_key_sha256)
    cota_encoded = checked(args.cota_public_key, args.cota_public_key_sha256)
    boot_key = decode_public_key(boot_encoded)
    cota_key = decode_public_key(cota_encoded)
    require(maintenance.public_der(boot_key) == maintenance.public_der(
        decode_public_key(boot_encoded)) and
        maintenance.public_der(cota_key) == maintenance.public_der(
        decode_public_key(cota_encoded)), "Public-key input changed during parsing")
    require(maintenance.public_der(boot_key) != maintenance.public_der(cota_key),
            "COTA and MCUboot roots must be distinct")
    report = maintenance.preflight(snapshot, boot_key)
    report["snapshotSecondaryToEndSha256"] = report.pop("preservedSha256")
    codec = Path(args.codec).resolve(strict=True)
    require(codec.is_relative_to((BOARD / "target/artifacts/host-tools").resolve()),
            "Codec must be in the U5 host-tools build root")
    codec_bytes = checked(codec, args.codec_sha256)
    point = cota_key.public_bytes(serialization.Encoding.X962,
                                  serialization.PublicFormat.UncompressedPoint)
    record, policy, layout = native_record(codec, point)
    expected_fields = {
        "schemaVersion", "environment", "epoch", "generation", "activeSlot", "recordBytes",
        "snapshotBytes", "flashStart", "flashBytes", "pageBytes", "programBytes", "trustSlot0",
        "trustSlot1", "admissionSlot0", "admissionSlot1", "installJournalStart",
        "installJournalBytes", "policySha256",
    }
    require(type(layout) is dict and set(layout) == expected_fields, "Unexpected codec schema")
    numeric = expected_fields - {"environment", "policySha256"}
    require(all(type(layout[name]) is int for name in numeric) and
            layout["schemaVersion"] == 1 and layout["environment"] == "release" and
            layout["epoch"] == 0 and layout["generation"] == 1 and layout["activeSlot"] == 0 and
            layout["flashStart"] == maintenance.BASE and layout["flashBytes"] == len(snapshot) and
            layout["recordBytes"] == len(record) == 544 and
            layout["snapshotBytes"] == len(policy) <= 512 and
            layout["pageBytes"] == 0x2000 and layout["programBytes"] == 16 and
            len(record) % layout["programBytes"] == 0 and layout["policySha256"] == sha(policy),
            "Codec identity, sizes or snapshot hash mismatch")
    # Keep this approved map pin independent of the generated helper metadata.
    require([layout[name] for name in ("trustSlot0", "trustSlot1", "admissionSlot0",
            "admissionSlot1", "installJournalStart", "installJournalBytes")] ==
            [0x081D8000, 0x081DA000, 0x081DC000, 0x081DE000, 0x081F0000, 0xC000],
            "Codec partition map differs from approved bootstrap scope")
    for field in ("trustSlot0", "trustSlot1", "admissionSlot0", "admissionSlot1"):
        start = layout[field] - maintenance.BASE
        require(maintenance.erased(snapshot[start:start + layout["pageBytes"]]),
                f"{field} is occupied/corrupt; first bootstrap requires erased full pages")
    start = layout["installJournalStart"] - maintenance.BASE
    require(maintenance.erased(snapshot[start:start + layout["installJournalBytes"]]),
            "Install journal is occupied; explicit state recovery/review required")
    address = layout["trustSlot0"]
    offset = address - maintenance.BASE
    end = offset + len(record)
    predicted = snapshot[:offset] + record + snapshot[end:]
    elf = single_record_elf(address, record)
    require(predicted[:offset] == snapshot[:offset] and predicted[end:] == snapshot[end:],
            "Bootstrap changed non-target Flash bytes")
    report.update({
        "schemaVersion": 1, "kind": "u5-offline-first-trust-preparation-v1",
        "toolSource": binding, "codecSha256": sha(codec_bytes),
        "bootPublicKeyFileSha256": sha(boot_encoded), "cotaPublicKeyFileSha256": sha(cota_encoded),
        "cotaKeyId": sha(point), "policy": layout,
        "artifacts": {"trust-record.bin": sha(record), "trust-snapshot.cbor": sha(policy),
                      "trust-bootstrap.elf": sha(elf)},
        "writeRanges": [[hex(address), hex(address + len(record))]], "eraseRanges": [],
        "preservedRanges": [
            {"start": hex(maintenance.BASE), "end": hex(address), "sha256": sha(snapshot[:offset])},
            {"start": hex(address + len(record)), "end": hex(maintenance.BASE + len(snapshot)),
             "sha256": sha(snapshot[end:])},
        ],
        "predictedFlashSha256": sha(predicted), "preparationOnly": True,
        "hardwareExecuted": False, "flashAuthorized": False, "privateKeyAccessed": False,
        "deploymentGate": "Fresh authoritative full readback, trusted maintenance, approved distinct "
        "public roots, native protection and valid measured power are required before separately "
        "scoped program-only write/readback. No erase, Admission, journal, floor or image write. "
        "This unsigned bundle is not authorization, protected commissioning or paired acceptance.",
    })
    # Reject inputs/source changed while the helper was running.
    require(source_binding() == binding and checked(codec, args.codec_sha256) == codec_bytes and
            checked(args.snapshot, args.snapshot_sha256) == snapshot and
            checked(args.boot_public_key, args.boot_public_key_sha256) == boot_encoded and
            checked(args.cota_public_key, args.cota_public_key_sha256) == cota_encoded,
            "Preparation inputs changed")
    return report, {"trust-record.bin": record, "trust-snapshot.cbor": policy,
                    "trust-bootstrap.elf": elf}


def manifest_bytes(report):
    return (json.dumps(report, indent=2) + "\n").encode("utf-8")


def prepare(args):
    output = Path(args.output).resolve()
    require(output.is_relative_to(EVIDENCE.resolve()) and output != EVIDENCE.resolve(),
            "Output must be a new directory under artifacts/u5")
    require(not output.exists(), "Output already exists; never overwrite a bundle")
    report, files = contents(args)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".trust-bootstrap-", dir=output.parent) as temporary:
        publish = Path(temporary) / "bundle"
        publish.mkdir()
        for name, data in files.items():
            (publish / name).write_bytes(data)
        (publish / "manifest.json").write_bytes(manifest_bytes(report))
        publish.rename(output)
    return report


def verify(args):
    output = Path(args.output).resolve(strict=True)
    require(output.is_relative_to(EVIDENCE.resolve()) and output != EVIDENCE.resolve(),
            "Bundle must be under artifacts/u5")
    require({p.name for p in output.iterdir()} == ARTIFACT_NAMES and
            all(p.is_file() and not p.is_symlink() for p in output.iterdir()),
            "Unexpected bundle files")
    report, files = contents(args)
    for name, data in files.items():
        require((output / name).read_bytes() == data, f"Bundle mismatch: {name}")
    require((output / "manifest.json").read_bytes() == manifest_bytes(report),
            "Bundle manifest mismatch")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("prepare", "verify"))
    for name in ("snapshot", "snapshot-sha256", "boot-public-key", "boot-public-key-sha256",
                 "cota-public-key", "cota-public-key-sha256", "codec", "codec-sha256", "output"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    try:
        report = prepare(args) if args.action == "prepare" else verify(args)
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"First Trust preparation refused: {exc}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
