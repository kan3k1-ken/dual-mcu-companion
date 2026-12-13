"""In-memory wire codec; no custody, serial I/O, key export or board action."""

from __future__ import annotations

import hashlib
import hmac
import struct

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

HELLO_BYTES = 232
REPLY_BYTES = 49
HKDF_INFO = b"companion-core:s3-host-fe-install:v1"


def seal_key(
    hello: bytes,
    recipient: ec.EllipticCurvePrivateKey,
    flash_key: bytes,
    *,
    expected_mac: bytes,
    expected_counter: int,
    expected_version: str,
    expected_binding: bytes,
    install: bool = False,
) -> bytes:
    """Seal one explicitly selected operation for an exact trusted USB hello.

    The caller establishes the direct-device/clean-maintenance-image trust and
    approved production custody before calling. The pre-security board cannot
    yet attest its identity cryptographically; a spoofed USB endpoint is outside
    this initial-provision transport boundary. No secret is persisted or logged.
    """
    if type(install) is not bool or not isinstance(recipient.curve, ec.SECP256R1):
        raise ValueError("Explicit operation and P256 recipient required")
    if len(flash_key) != 32 or flash_key in (b"\0" * 32, b"\xff" * 32):
        raise ValueError("XTS128 requires a nondegenerate 32-byte protected key")
    if len(expected_mac) != 6 or len(expected_binding) != 32 or not 1 <= expected_counter <= 0x7FFFFFFF:
        raise ValueError("Exact approved device/counter/binding required")
    version = expected_version.encode("ascii")
    if not version or len(version) > 31 or b"\0" in version or b"-dirty" in version:
        raise ValueError("Clean exact application version required")
    if len(hello) != HELLO_BYTES or hello[:8] != b"COTAFEK1":
        raise ValueError("Unsupported installer hello")
    if hello[12:16] != b"\x01\x01\0\0" or hello[22:24] != b"\0\0" or hello[229:] != b"\0\0\0":
        raise ValueError("Exact KEY1/protocol/reserved fields required")
    public = recipient.public_key().public_bytes(
        serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint
    )
    if (
        struct.unpack_from("<I", hello, 8)[0] != expected_counter
        or not hmac.compare_digest(hello[16:22], expected_mac)
        or not hmac.compare_digest(hello[133:165], hashlib.sha256(public).digest())
        or not hmac.compare_digest(hello[165:197], expected_binding)
        or not hmac.compare_digest(hello[197:229], version.ljust(32, b"\0"))
    ):
        raise ValueError("Device, clean source, recipient or approved custody differs")
    peer = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), hello[24:89])
    shared = recipient.exchange(ec.ECDH(), peer)
    session = HKDF(algorithm=hashes.SHA256(), length=32, salt=hello[89:121], info=HKDF_INFO).derive(shared)
    return AESGCM(session).encrypt(hello[121:133], bytes([int(install)]) + flash_key, hello)
