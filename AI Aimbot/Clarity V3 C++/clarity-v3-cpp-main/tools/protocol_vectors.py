#!/usr/bin/env python3
"""Generate the protocol test vectors (protocol/spec.md §9).

These are the tie-breaker between the C++ client and the Go server: both sides assert
them in CI, so a drift in token format, key derivation or AEAD framing fails loudly
instead of turning into a silent auth weakening.

Deliberately generated with the *standard library + cryptography* rather than by either
implementation, so the vectors are not "whatever the client happens to produce".

Usage:
    py -3.10 tools/protocol_vectors.py
    py -3.10 tools/protocol_vectors.py --check    # verify without rewriting
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

from cryptography.hazmat.primitives import hashes, hmac, serialization
from cryptography.hazmat.primitives.asymmetric import ed25519
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "protocol" / "vectors"

HKDF_INFO = b"clarity-payload-v1"
B64_VARIANT = "urlsafe-nopad"


# ---------------------------------------------------------------------------
# helpers (must match the spec exactly - this file is the definition of correct)
# ---------------------------------------------------------------------------

def b64u(raw: bytes) -> str:
    import base64
    return base64.urlsafe_b64encode(raw).decode().rstrip("=")


def hexs(raw: bytes) -> str:
    return raw.hex()


def le64(n: int) -> bytes:
    return n.to_bytes(8, "little")


def le32(n: int) -> bytes:
    return n.to_bytes(4, "little")


def canonical_payload() -> dict:
    """A representative token payload. Field order matters: the signature covers the
    serialised bytes, so both sides must serialise identically (sorted keys, no spaces)."""
    return {
        "proto": 1,
        "kid": "k1",
        "sub": "1182736450192837465",
        "sid": "c2lkLXNlc3Npb24tYQ",          # 16 bytes b64url = "sid-session-a"
        "nonce": b64u(bytes(range(32))),
        "hwid": hashlib.sha256(b"fixture-hwid").hexdigest(),
        "sk": b64u(bytes((i * 7 + 3) & 0xFF for i in range(32))),
        "ent": ["pro"],
        "iat": 1760000000000,
        "exp": 1760000060000,
        "ver": "3.2.1",
        "state": "active",
    }


def canonical_bytes(payload: dict) -> bytes:
    return json.dumps(payload, sort_keys=True, separators=(",", ":")).encode()


# ---------------------------------------------------------------------------
# vectors
# ---------------------------------------------------------------------------

def v_token() -> dict:
    seed = bytes(range(32))
    priv = ed25519.Ed25519PrivateKey.from_private_bytes(seed)
    pub = priv.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw)

    payload = canonical_payload()
    body = canonical_bytes(payload)
    segment = b64u(body).encode()
    sig = priv.sign(segment)

    return {
        "kind": "token",
        "note": "spec §3. Signature covers the ASCII bytes of the first segment only.",
        "seed_hex": hexs(seed),
        "pubkey_hex": hexs(pub),
        "payload": payload,
        "payload_json_sorted": body.decode(),
        "payload_b64": segment.decode(),
        "sig_hex": hexs(sig),
        "token": f"{segment.decode()}.{b64u(sig)}",
        "expect": {
            "verify_ok": True,
            "reason": "reference token - signature, nonce, exp and sid all consistent",
        },
    }


def v_token_rejects() -> dict:
    """The rejection cases from spec §3. Each carries a mutation of the good vector."""
    seed = bytes(range(32))
    priv = ed25519.Ed25519PrivateKey.from_private_bytes(seed)
    pub = priv.public_key().public_bytes(
        serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    good = canonical_payload()
    good_seg = b64u(canonical_bytes(good)).encode()
    good_sig = priv.sign(good_seg)

    cases: list[dict] = []

    def add(name: str, payload: dict, sig: bytes, expect_reason: str,
            signature_valid: bool, ctx: dict | None = None) -> None:
        seg = b64u(canonical_bytes(payload)).encode()
        cases.append({
            "name": name,
            "payload": payload,
            "segment_b64": seg.decode(),
            "sig_hex": hexs(sig),
            # declared explicitly so the client test does not have to infer it: False
            # means the signature layer itself must reject, True means the signature is
            # fine and the *semantic* check is what must reject
            "signature_valid": signature_valid,
            "expect": {"verify_ok": False, "reason": expect_reason},
            **(ctx or {}),
        })

    # 1. tampered payload, original signature -> signature no longer covers the body
    bad = dict(good)
    bad["sub"] = "9999999999999999999"
    add("tampered_payload", bad, good_sig,
        "signature does not cover the modified body", signature_valid=False)

    # 2. valid signature, wrong key
    other = ed25519.Ed25519PrivateKey.from_private_bytes(bytes([9]) * 32)
    add("wrong_key", good, other.sign(good_seg),
        "signed by a key the client does not embed", signature_valid=False)

    # 3. expired (signature is good - only exp is in the past)
    exp = dict(good)
    exp["exp"] = exp["iat"] + 1
    add("expired", exp, priv.sign(b64u(canonical_bytes(exp)).encode()),
        "exp <= server_time", signature_valid=True,
        ctx={"server_time_ms": good["iat"] + 1000})

    # 4. nonce mismatch
    n = dict(good)
    n["nonce"] = b64u(b"\xff" * 32)
    add("nonce_mismatch", n, priv.sign(b64u(canonical_bytes(n)).encode()),
        "token nonce != the one this session sent", signature_valid=True,
        ctx={"client_nonce": good["nonce"]})

    # 5. hwid mismatch
    h = dict(good)
    h["hwid"] = hashlib.sha256(b"other-machine").hexdigest()
    add("hwid_mismatch", h, priv.sign(b64u(canonical_bytes(h)).encode()),
        "token hwid != local fingerprint", signature_valid=True,
        ctx={"client_hwid": good["hwid"]})

    # 6. sid mismatch (cross-session substitution)
    s = dict(good)
    s["sid"] = "b3RoZXItc2Vzc2lvbg"
    add("sid_mismatch", s, priv.sign(b64u(canonical_bytes(s)).encode()),
        "token sid != session the client holds", signature_valid=True,
        ctx={"client_sid": good["sid"]})

    # 7. proto version ahead of the client
    p = dict(good)
    p["proto"] = 2
    add("proto_ahead", p, priv.sign(b64u(canonical_bytes(p)).encode()),
        "proto > client's supported version", signature_valid=True)

    return {
        "kind": "token_rejects",
        "note": "spec §3. Every case must be rejected by the *stated* check, not by an "
                "accidental signature failure - only wrong_key is a signature failure.",
        "pubkey_hex": hexs(pub),
        "cases": cases,
    }


def v_heartbeat() -> dict:
    sk = bytes((i * 5 + 1) & 0xFF for i in range(32))
    challenge = bytes((i * 11 + 7) & 0xFF for i in range(32))
    server_time = 1760000123000

    message = challenge + le64(server_time)
    mac = hmac.HMAC(sk, hashes.SHA256())
    mac.update(message)

    return {
        "kind": "heartbeat",
        "note": "spec §5.2. response = HMAC-SHA256(sk, challenge || le64(server_time))",
        "sk_hex": hexs(sk),
        "challenge_hex": hexs(challenge),
        "server_time": server_time,
        "message_hex": hexs(message),
        "response_hex": hexs(mac.finalize()),
    }


def v_payload_aead() -> dict:
    sk = bytes((i * 13 + 5) & 0xFF for i in range(32))
    sid = "c2lkLXNlc3Npb24tYQ"
    version = 7
    plaintext = b"MZ" + bytes(range(256)) * 3        # a fake PE image

    key = HKDF(algorithm=hashes.SHA256(), length=32, salt=sid.encode(), info=HKDF_INFO
               ).derive(sk)
    nonce = hashlib.sha256(le32(version) + sk).digest()[:12]
    aad = HKDF_INFO + le32(version) + sid.encode()

    blob = AESGCM(key).encrypt(nonce, plaintext, aad)

    return {
        "kind": "payload_aead",
        "note": "spec §6. key = HKDF-SHA256(sk, salt=sid, info); nonce = SHA256(ver||sk)[:12]; "
                "AAD = info || le32(ver) || sid. Body is one GCM message (ct||tag).",
        "sk_hex": hexs(sk),
        "sid": sid,
        "version": version,
        "key_hex": hexs(key),
        "nonce_hex": hexs(nonce),
        "aad_hex": hexs(aad),
        "plaintext_hex": hexs(plaintext),
        "ciphertext_hex": hexs(blob[:-16]),
        "tag_hex": hexs(blob[-16:]),
        "body_hex": hexs(blob),
    }


def v_error_codes() -> dict:
    codes = [
        ("pending", 200), ("no_license", 403), ("banned", 403), ("suspended", 403),
        ("session_superseded", 409), ("session_expired", 401), ("bad_response", 401),
        ("device_mismatch", 403), ("outdated", 426), ("rate_limited", 429),
        ("key_required", 403),
    ]
    return {
        "kind": "error_codes",
        "note": "spec §7. Client must map every code to the stated action.",
        "codes": [{"code": c, "http": h} for c, h in codes],
    }


VECTORS = {
    "token": v_token,
    "token_rejects": v_token_rejects,
    "heartbeat": v_heartbeat,
    "payload_aead": v_payload_aead,
    "error_codes": v_error_codes,
}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true", help="compare, do not write")
    args = ap.parse_args()

    OUT.mkdir(parents=True, exist_ok=True)
    rc = 0
    for name, fn in VECTORS.items():
        data = fn()
        path = OUT / f"{name}.json"
        text = json.dumps(data, indent=2, sort_keys=False) + "\n"
        if args.check:
            old = path.read_text() if path.exists() else ""
            if old != text:
                print(f"  DIFF {name}.json")
                rc = 1
            else:
                print(f"  ok   {name}.json")
        else:
            path.write_text(text)
            print(f"  wrote {name}.json")

    # self-check the reference token before trusting it
    tok = json.loads((OUT / "token.json").read_text())
    seg, sig = tok["token"].split(".")
    import base64
    pad = lambda s: s + "=" * (-len(s) % 4)
    pub = ed25519.Ed25519PublicKey.from_public_bytes(bytes.fromhex(tok["pubkey_hex"]))
    pub.verify(base64.urlsafe_b64decode(pad(sig)), seg.encode())
    print("  self-check: reference token verifies")

    return rc


if __name__ == "__main__":
    sys.exit(main())
