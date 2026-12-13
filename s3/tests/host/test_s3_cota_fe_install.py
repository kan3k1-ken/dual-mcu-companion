"""Real firmware/SDK crypto subprocess versus independent host implementation.

Synthetic scalar/key fixtures only; ciphertext crosses stdin. No production
custody, serial connection, plaintext file or hardware effect.
"""

from __future__ import annotations

import argparse
import base64
import json
from pathlib import Path
import subprocess
import sys

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from cota_fe_install_wire import HKDF_INFO, seal_key  # noqa: E402

RECIPIENT = ec.derive_private_key(1, ec.SECP256R1())
KEY = bytes(range(1, 33))
BINDING = b"\xa5" * 32
EXPECTED = dict(
    expected_mac=bytes.fromhex("020000000001"),
    expected_counter=2,
    expected_version="1234567",
    expected_binding=BINDING,
)
checks = 0


def raw_seal(hello: bytes, plain: bytes, recipient=RECIPIENT) -> bytes:
    peer = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), hello[24:89])
    shared = recipient.exchange(ec.ECDH(), peer)
    session = HKDF(algorithm=hashes.SHA256(), length=32, salt=hello[89:121], info=HKDF_INFO).derive(shared)
    return AESGCM(session).encrypt(hello[121:133], plain, hello)


def changed(data: bytes, offset: int) -> bytes:
    return data[:offset] + bytes([data[offset] ^ 1]) + data[offset + 1:]


def exchange(exe: Path, flags=(), make_reply=None, result=1, writes=0) -> bytes | None:
    global checks
    process = subprocess.Popen([str(exe), *flags], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        first = process.stdout.readline()
        hello = None
        reply = b""
        if first.startswith(b"H "):
            hello = base64.b64decode(first[2:].strip(), validate=True)
            assert len(hello) == 232
            reply = make_reply(hello) if make_reply else seal_key(hello, RECIPIENT, KEY, **EXPECTED)
            first = b""
        rest, error = process.communicate(reply, timeout=15)
        assert process.returncode == 0, f"SDK harness failure for {flags}: {error.decode()}"
        status = json.loads(first + rest)
        assert status["result"] == result, f"Unexpected result for {flags}: {status}"
        assert status["writes"] == status["write_attempts"] == writes, status
        assert status["errors"] == 0, status
        assert status["entropy_enabled"] == status["entropy_disabled"] <= 1, status
        assert status["crypt"] == (2 if "crypt" in flags else 0), status
        assert status["sb"] == int("sb" in flags) and status["fe"] == int("fe" in flags), status
        checks += 1
        return hello
    finally:
        if process.poll() is None:
            process.kill()
            process.communicate()


def refused(hello: bytes, **overrides) -> bytes:
    options = {**EXPECTED, **overrides}
    try:
        seal_key(hello, RECIPIENT, KEY, **options)
    except (ValueError, TypeError):
        return b""
    raise AssertionError("Host accepted mismatched approved identity/operation")


def run(exe: Path, bad_recipient: Path, bad_binding: Path) -> None:
    hello = exchange(exe)
    exchange(exe, make_reply=lambda h: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True), result=2, writes=1)
    for flag in (
        "keys", "writes", "changed", "counter0", "storage", "ranges", "coverage",
        "null-keys", "null-storage", "null-emit", "null-receive",
    ):
        exchange(exe, [flag], result=3)
    for flag in (
        "sb", "fe", "external", "crypt", "crypt-read-fail", "occupied", "key0", "key1-purpose",
        "key0-protection1", "key0-protection2", "key0-protection4", "size", "size-fail",
        "xts1", "xts2", "xts3", "xts4", "xts5", "xts256a", "xts256b",
    ):
        exchange(exe, [flag], result=4)
    for flag in ("version-dirty", "version-empty", "version-long", "app-null", "counter-mismatch", "mac-fail"):
        exchange(exe, [flag], result=5)
    exchange(exe, ["emit-fail"], result=6)
    exchange(exe, ["receive-fail"], result=6)
    for stage in range(1, 9):
        exchange(exe, [f"crypto{stage}"], result=5)
    for flag in ("write-fail", "protect-fail", "key1-protection1", "key1-protection2", "key1-protection4"):
        exchange(exe, [flag], make_reply=lambda h: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True), result=8, writes=1)
    exchange(exe, ["drift"], make_reply=lambda h: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True), result=4)
    exchange(exe, ["crypt-read-drift"], make_reply=lambda h: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True), result=4)
    for offset in range(49):
        exchange(exe, make_reply=lambda h, i=offset: changed(seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True), i), result=5)
    for count in (0, 1, 16, 32, 33, 48):
        exchange(exe, make_reply=lambda h, n=count: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True)[:n], result=6)
    exchange(exe, make_reply=lambda h: seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True) + b"\0", result=6)
    exchange(exe, make_reply=lambda h: raw_seal(h, b"\x02" + KEY), result=7)
    for degenerate in (b"\0" * 32, b"\xff" * 32):
        exchange(exe, make_reply=lambda h, k=degenerate: raw_seal(h, b"\x01" + k), result=7)
    saved = []
    exchange(exe, make_reply=lambda h: saved.append(seal_key(h, RECIPIENT, KEY, **EXPECTED, install=True)) or saved[-1], result=2, writes=1)
    exchange(exe, make_reply=lambda h: saved[0], result=5)
    other = ec.derive_private_key(2, ec.SECP256R1())
    exchange(exe, make_reply=lambda h: raw_seal(h, b"\x01" + KEY, other), result=5)
    for offset in (0, 8, 12, 13, 14, 16, 22, 89, 121, 133, 165, 197, 229):
        # Even independently valid ciphertext for a changed AAD/session is rejected.
        exchange(exe, make_reply=lambda h, i=offset: raw_seal(changed(h, i), b"\x01" + KEY), result=5)
    for options in (
        {"expected_mac": b"\0" * 6}, {"expected_counter": 3}, {"expected_version": "different"},
        {"expected_binding": b"\0" * 32}, {"expected_version": "1234567-dirty"}, {"install": 1},
        {"expected_counter": 0}, {"expected_mac": b"\0"}, {"expected_binding": b""},
    ):
        exchange(exe, make_reply=lambda h, o=options: refused(h, **o), result=6)
    for offset in (0, 12, 13, 14, 22, 133, 165, 197, 229):
        exchange(exe, make_reply=lambda h, i=offset: refused(changed(h, i)), result=6)
    for invalid in (hello[:-1], hello + b"\0", hello[:24] + b"\0" * 65 + hello[89:]):
        exchange(exe, make_reply=lambda h, bad=invalid: refused(bad), result=6)
    exchange(bad_recipient, result=5)
    exchange(bad_binding, result=5)
    print(f"PASS: {checks} real-SDK/independent-host exchanges; explicit validate/install, protected KEY1 only, every ciphertext/tag byte, session replay, drift, malformed identity and all crypto/SDK/transport refusals; no hardware effect")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--bad-recipient", required=True, type=Path)
    parser.add_argument("--bad-binding", required=True, type=Path)
    args = parser.parse_args()
    run(args.executable, args.bad_recipient, args.bad_binding)
