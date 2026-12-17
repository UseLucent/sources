# Wire protocol — v1

The contract between the client (`client/`) and the server (`server/authd`, `server/bot`).
Both sides implement this independently; `protocol/vectors/` is the tie-breaker. If an
implementation disagrees with a vector, the implementation is wrong.

Status: **frozen for v1.** Any change requires a vector regeneration and a note in
`docs/DECISIONS.md`; incompatible changes bump `proto`.

---

## 1. Conventions

| Thing | Rule |
|---|---|
| Encoding | UTF-8 JSON bodies, `Content-Type: application/json` |
| Binary in JSON | base64url, **no padding** (`-` `_` alphabet) |
| Integers | JSON numbers; all times are **milliseconds since epoch, UTC, int64** |
| Transport | HTTPS only, TLS 1.2+. The client pins the server public key. |
| Paths | all under `/v1/` |
| Auth | `Authorization: Bearer <token>` where noted |
| `proto` | protocol version integer in every token; client rejects `proto > 1` |

**The client never invents time.** Every response carries `server_time`; the client uses a computed
offset from it, never the local wall clock, for expiry decisions.

---

## 2. Endpoints

### 2.1 `POST /v1/session/start`
Begins a login. Unauthenticated.

```json
{ "nonce": "<32 random bytes, b64url>",
  "client_ver": "3.2.1",
  "hwid": "<64 hex chars>" }
```

Response:
```json
{ "session_id": "<22 chars b64url, 16 random bytes>",
  "login_url": "https://auth.example.com/login?s=<session_id>",
  "expires_in": 300, "server_time": 1760000000000 }
```

`login_url` may be any host; the client opens it verbatim. The pending session is single-use and
expires in 300 s.

### 2.2 `GET /v1/login` → `302` to the identity provider
Server-side only; not called by the client. Carries `state` (CSRF) and a PKCE challenge. The
provider's registered redirect URI is `/v1/callback`.

### 2.3 `GET /v1/callback`
Server-side only. Validates `state`, exchanges the code (PKCE), fetches the account id once, then
discards the provider token. Marks the pending session `ready` and renders a "you can close this
tab" page.

### 2.4 `POST /v1/poll`
The client polls this while the browser flow is open.

```json
{ "session_id": "<id>" }
```

- still pending → `{ "status": "pending", "server_time": ... }`
- failed → `{ "status": "error", "code": "<error code>", "server_time": ... }`
- ready → see **§5.1** (this is the first token, and it carries the first challenge)
- called twice after ready → `410` (single-use)

Poll interval: client starts at 700 ms, backs off to 2 s. Server rate-limits per `session_id` and
per IP.

### 2.5 `POST /v1/heartbeat`
The enforcement mechanism. `Authorization: Bearer <token>`.

```json
{ "response": "<32 bytes b64url|null>", "note": "optional free text" }
```

- `response == null` → challenge-only mode (used only if a client lost its challenge)
- otherwise verified against the challenge last issued for this session

Success (HTTP 200): full **§5.1** payload with the **next** challenge.
Failure (HTTP 401/403): `{ "status": "error", "code": "...", "server_time": ... }`.

Exactly one `state == active` session per account: a new login revokes the previous session, which
is reported to the old client as `code: "session_superseded"`.

### 2.6 `GET /v1/payload`
`Authorization: Bearer <token>`, query `?ver=<payload_version>`.
Returns the encrypted payload (§6) or `304` if `ver` matches.

### 2.7 `POST /v1/device/reset`
`Authorization: Bearer <token>`. Clears the account's registered device so the next heartbeat
re-registers the current one. Rate-limited by a cooldown; the response states the next allowed
time.

---

## 3. Token

`<b64url(payload)>.<b64url(sig)>` — **Ed25519 over the ASCII bytes of the first segment.**

Payload:
```json
{ "proto": 1, "kid": "k2",
  "sub": "<account id>", "sid": "<session id>",
  "nonce": "<the nonce the client sent to /session/start, b64url>",
  "hwid": "<64 hex chars>",
  "sk": "<32 random bytes, b64url>",
  "ent": ["pro"], "iat": 1760000000000, "exp": 1760000060000,
  "ver": "3.2.1", "state": "active" }
```

Rules:
- `exp - iat` is one heartbeat interval (60 000 ms). There is **no** longer-lived login window.
- `sk` is the current session key (§4). It is inside the signed payload, so it needs no separate
  transport protection.
- `kid` selects the verification key. The client embeds **two** public keys (current + next) so a
  rotation never bricks installed clients.

Client verification — reject unless **all** hold:
1. Signature verifies under the embedded public key for `kid`.
2. `proto == 1` and `ver` is accepted (version gate).
3. `nonce` equals the one this client generated for this session.
4. `hwid` equals the local fingerprint.
5. `iat`/`exp` are consistent with the server-time offset; `exp` not passed.
6. `sid` matches the session the client thinks it has (guards against cross-session substitution).

Comparisons of `nonce`, `sk` and signatures use constant-time compares.

---

## 4. Session key and derivations

`sk` is 32 random bytes, fresh in **every** token. It is server-side only in the sense that it is
never persisted — it lives inside the signed token.

| Derived value | Formula |
|---|---|
| challenge response | `HMAC-SHA256(sk, challenge ‖ le64(server_time))` |
| payload key | `HKDF-SHA256(ikm=sk, salt=sid, info="clarity-payload-v1", len=32)` |
| payload nonce | first 12 bytes of `SHA256(payload_version ‖ sk)` |

A captured `sk` is useless within one interval, and a captured challenge/response pair is useless
for the next challenge.

---

## 5. Challenge–response

### 5.1 Success body (used by both `/poll` and `/heartbeat`)
```json
{ "status": "ok", "token": "<token>",
  "challenge": "<32 random bytes, b64url>",
  "server_time": 1760000000000,
  "interval_ms": 60000,
  "flags": { "device_reset_due": false } }
```

`/poll` returns the **first** challenge; each subsequent `/heartbeat` response returns the next.
The client is therefore always sitting on exactly one unconsumed challenge.

- A challenge is single-use: consumed by the next `POST /v1/heartbeat`, valid for 2 × interval.
- The server keeps only the newest challenge per session.
- The client stops rotating if a heartbeat fails, and treats the session as dead after
  `interval_ms * 2` without a fresh token (`sk` and the payload key are wiped, the payload
  degrades).

### 5.2 Response computation
```
response = HMAC-SHA256(sk, challenge_bytes ‖ le64(server_time))
```
`server_time` is taken from the response that carried the challenge.

---

## 6. Payload encryption

`GET /v1/payload` returns:
```
[4 bytes LE: version][12 bytes nonce][ciphertext][16 bytes GCM tag]
```
- cipher: AES-256-GCM with the key of §4
- AAD: `"clarity-payload-v1"` ‖ le32(version) ‖ sid
- plaintext: the DLL image (raw PE)
- `version` increments on every payload change; the client caches it only for the session
  (the payload is memory-only, never written to disk)

The client must reject a payload whose GCM tag fails, and must not fall back to a cached plaintext.

---

## 7. Errors

```json
{ "status": "error", "code": "no_license", "message": "human text", "server_time": 1760000000000 }
```

| code | HTTP | Meaning / client action |
|---|---|---|
| `pending` | 200 | not an error; keep polling |
| `no_license` | 403 | account has no redeemed licence — point at the redeem command |
| `banned` | 403 | terminal until changed |
| `suspended` | 403 | temporary; report retry-after |
| `session_superseded` | 409 | another login took over — stop the payload, show a notice |
| `session_expired` | 401 | re-login |
| `bad_response` | 401 | challenge mismatch — one automatic retry, then re-login |
| `device_mismatch` | 403 | hardware changed / too many devices — offer the reset flow |
| `outdated` | 426 | client below minimum version — link to the new build |
| `rate_limited` | 429 | honour `retry-after` |
| `key_required` | 403 | account exists but never redeemed — point at the redeem command |

Error responses to unauthenticated callers must not reveal whether an account exists beyond what
the code already implies.

---

## 8. Security rules (non-negotiable)

1. Client secret and the Ed25519 private key exist only on the server.
2. `/session/start`, `/poll`, `/callback`, `/heartbeat` are rate-limited per IP **and** per account.
3. `state` single-use; `code` single-use; `session_id` single-use for the poll hand-off.
4. Pending sessions expire in 300 s and are garbage-collected.
5. Any token field the client cannot verify is treated as untrusted input (bounds-checked before
   use).
6. The `/payload` response depends only on an `active` session — the same auth path as everything
   else, no exception.
7. Server time is authoritative; local clock rollback must change nothing.
8. Rotating the signing key = publish the new public key to clients **before** signing with it
   (hence `kid` + two embedded keys).

---

## 9. Vectors

`protocol/vectors/*.json` + `.bin`, same container as the parity fixtures
(see `docs/PARITY.md`). Each vector names the operation and carries fixed inputs and expected
outputs. Required v1 set:

| Vector | Covers |
|---|---|
| `token_sign_verify` | canonical payload → exact token bytes → verify accept |
| `token_reject_*` | bad signature, wrong nonce, expired, wrong hwid, wrong `kid` |
| `heartbeat_response` | challenge + server_time → exact HMAC bytes |
| `payload_key_derive` | sk + sid + version → key, nonce, ciphertext, tag |
| `error_codes` | the table in §7, exact bodies |

Server regenerates them; the client asserts them in CI.

---

## 10. What the client must never do

- Store a boolean "logged in". It holds a token and a challenge, nothing else.
- Trust a payload that decrypted under an old key.
- Keep working when the server is unreachable (there is no offline mode, by design).
- Send `sk`, the provider access token, or any server secret anywhere.
