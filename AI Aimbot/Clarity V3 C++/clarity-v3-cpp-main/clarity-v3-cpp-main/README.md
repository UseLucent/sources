# Clarity V3 — C++

C++ port of the Python `clarity-v3-python` client, plus its auth server and Discord bot.

**Taking over the repo:** [`HANDOFF.md`](HANDOFF.md) — read this first.
**Start here:** [`PLAN.md`](PLAN.md) — the plan of attack and phase gates.
**Current state:** [`PROGRESS.md`](PROGRESS.md) — what is done, what is next, what is blocked.
**Reviewing a turn:** [`CHECK.md`](CHECK.md) — the between-turn review prompt.

| | |
|---|---|
| Status | C1 complete · C2 (platform layer) starting |
| Oracle | [`oracle/`](oracle) → `lnnrlol/clarity-v3-python`, pinned commit |
| Target | Windows 10/11 x64, MSVC, Qt6 |

## Quick start

```powershell
.\tools\fetch-deps.ps1            # vcpkg + Qt6 + inference runtime (once)
git submodule update --init --recursive

. .\tools\dev-shell.ps1           # MSVC environment (dot-source)
cmake --preset default            # or: --preset vs  (no dev shell needed)
cmake --build build/default
ctest --test-dir build/default --output-on-failure
```

## Layout

| Path | Contents |
|---|---|
| `client/core` | shared plain logic: config, device id, crypto, key codes, IPC contract |
| `client/loader` | small native exe: login window, heartbeat, dependency fetch, memory loader |
| `client/payload` | the engine, mapped into the loader and inert without a live session |
| `client/gui` | Qt6 menu, on-screen overlay, live viewer |
| `server/` | Go auth server and bot |
| `protocol/` | the client↔server contract and its test vectors |
| `tools/` | dev shell, dependency fetch, fixture dumper, parity runner |
| `tests/` | unit tests and golden parity fixtures |

## Ground rules

1. The Python tree in `oracle/` is the **behavioural reference**. Ports are verified against it
   with golden fixtures (`tools/oracle_dump.py` → `tests/parity/`), never by eye.
2. Never hand-edit a fixture. Change the dumper, regenerate.
3. A phase is done when its **gate command** passes — `PLAN.md` §6.
4. Commit at the end of every work turn.
