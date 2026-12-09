#!/usr/bin/env python3
"""tilly-expand blotter: shared institutional memory for the Tilly SDK wave.

The blotter is an append-only journal plus atomically replaced per-worker
records under /dev/shm/tilly-expand.  Every mutation takes an exclusive
flock on session.lock.  It deliberately mirrors the moonstone/mahak
coordination protocol (manifest, workers, contracts, verdicts, journal) so
the eight implementation workers can exchange contracts without a broker.

Usage:
  blotter.py init --session tilly-expand --workers Atlas,Broker,...
  blotter.py status --worker Flint --state working --detail '{"owns": [...]}'
  blotter.py contract --worker Flint --name sdk.directive --body @file.json
  blotter.py review --worker Atlas --id directive --body @verdict.json
  blotter.py note --worker Flint --kind decision --body @note.json
  blotter.py journal [--tail N]
  blotter.py show --worker Flint
"""

from __future__ import annotations

import argparse
import fcntl
import hashlib
import json
import os
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(os.environ.get("TILLY_BLOTTER", "/dev/shm/tilly-expand"))


def now_ns() -> int:
    return time.time_ns()


def atomic_write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.")
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(text)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def locked():
    ROOT.mkdir(parents=True, exist_ok=True)
    lock = open(ROOT / "session.lock", "a+")
    fcntl.flock(lock.fileno(), fcntl.LOCK_EX)
    return lock


def unlock(lock) -> None:
    fcntl.flock(lock.fileno(), fcntl.LOCK_UN)
    lock.close()


def append(name: str, record: dict) -> None:
    line = json.dumps(record, sort_keys=True, separators=(",", ":")) + "\n"
    with open(ROOT / name, "a", encoding="utf-8") as handle:
        handle.write(line)
        handle.flush()
        os.fsync(handle.fileno())


def revision() -> int:
    journal = ROOT / "journal.ndjson"
    if not journal.exists():
        return 0
    return sum(1 for _ in journal.open("r", encoding="utf-8"))


def record(actor: str, kind: str, data: dict) -> dict:
    rev = revision() + 1
    event = {"v": 1, "revision": rev, "actor": actor, "kind": kind,
             "timestamp_ns": now_ns(), "data": data}
    append("journal.ndjson", event)
    return event


def read_json(path: Path, default):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return default


def cmd_init(args) -> int:
    fd = locked()
    try:
        workers = [w.strip() for w in args.workers.split(",") if w.strip()]
        manifest = {
            "v": 1, "session": args.session, "root": str(ROOT),
            "created_ns": now_ns(), "workers": workers,
            "roles": {w: ("orchestrator" if i == 0 else "broker" if i == 1
                          else f"territory-{i - 1}")
                      for i, w in enumerate(workers)},
        }
        atomic_write(ROOT / "manifest.json", json.dumps(manifest, indent=2) + "\n")
        for worker in workers:
            atomic_write(ROOT / "workers" / f"{worker}.json",
                         json.dumps({"v": 1, "worker": worker, "state": "idle",
                                     "revision": 0, "updated_ns": now_ns()},
                                    indent=2) + "\n")
        record("Atlas", "session-start", {"workers": workers, "session": args.session})
        return 0
    finally:
        unlock(fd)


def body(args) -> dict:
    if args.body == "-":
        return json.load(sys.stdin)
    if args.body.startswith("@"):
        return json.loads(Path(args.body[1:]).read_text(encoding="utf-8"))
    return json.loads(args.body)


def cmd_status(args) -> int:
    fd = locked()
    try:
        detail = json.loads(args.detail) if args.detail else {}
        state = {"v": 1, "worker": args.worker, "state": args.state,
                 "detail": detail, "revision": revision() + 1, "updated_ns": now_ns()}
        atomic_write(ROOT / "workers" / f"{args.worker}.json",
                     json.dumps(state, indent=2, sort_keys=True) + "\n")
        record(args.worker, "status", {"state": args.state, "detail": detail})
        return 0
    finally:
        unlock(fd)


def cmd_contract(args) -> int:
    fd = locked()
    try:
        payload = body(args)
        digest = hashlib.sha256(
            json.dumps(payload, sort_keys=True).encode()).hexdigest()[:16]
        current = read_json(ROOT / "contracts" / f"{args.name}.json", None)
        rev = 1 if current is None else current.get("revision", 1) + 1
        document = {"v": 1, "name": args.name, "revision": rev, "owner": args.worker,
                    "digest": digest, "created_ns": now_ns(), "contract": payload}
        atomic_write(ROOT / "contracts" / f"{args.name}.json",
                     json.dumps(document, indent=2, sort_keys=True) + "\n")
        atomic_write(ROOT / "contracts" / f"{args.name}.r{rev}.json",
                     json.dumps(document, indent=2, sort_keys=True) + "\n")
        record(args.worker, "contract", {"name": args.name, "revision": rev,
                                         "digest": digest})
        return 0
    finally:
        unlock(fd)


def cmd_review(args) -> int:
    fd = locked()
    try:
        payload = body(args)
        document = {"v": 1, "id": args.id, "reviewer": args.worker,
                    "created_ns": now_ns(), "verdict": payload}
        atomic_write(ROOT / "verdicts" / f"{args.id}.json",
                     json.dumps(document, indent=2, sort_keys=True) + "\n")
        record(args.worker, "review", {"id": args.id,
                                       "verdict": payload.get("verdict", "unknown")})
        return 0
    finally:
        unlock(fd)


def cmd_note(args) -> int:
    fd = locked()
    try:
        payload = body(args)
        if args.kind == "decision":
            append("decisions.ndjson", {"v": 1, "actor": args.worker,
                                        "timestamp_ns": now_ns(), "decision": payload})
        record(args.worker, args.kind, payload)
        return 0
    finally:
        unlock(fd)


def cmd_journal(args) -> int:
    path = ROOT / "journal.ndjson"
    if not path.exists():
        return 0
    lines = path.read_text(encoding="utf-8").splitlines()
    for line in lines[-args.tail:]:
        print(line)
    return 0


def cmd_show(args) -> int:
    path = ROOT / "workers" / f"{args.worker}.json"
    print(path.read_text(encoding="utf-8"), end="")
    return 0


def cmd_snapshot(args) -> int:
    fd = locked()
    try:
        target = Path(args.destination)
        if target.exists():
            print(f"{target}: exists", file=sys.stderr)
            return 1
        target.mkdir(parents=True)
        for entry in ROOT.iterdir():
            if entry.name == "session.lock":
                continue
            if entry.is_dir():
                for child in entry.iterdir():
                    (target / entry.name).mkdir(exist_ok=True)
                    (target / entry.name / child.name).write_bytes(child.read_bytes())
            else:
                (target / entry.name).write_bytes(entry.read_bytes())
        atomic_write(target / "SNAPSHOT.json",
                     json.dumps({"session": "tilly-expand", "revision": revision(),
                                 "taken_ns": now_ns()}, indent=2) + "\n")
        return 0
    finally:
        unlock(fd)


def main() -> int:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("init")
    p.add_argument("--session", default="tilly-expand")
    p.add_argument("--workers", required=True)
    p.set_defaults(fn=cmd_init)

    p = sub.add_parser("status")
    p.add_argument("--worker", required=True)
    p.add_argument("--state", required=True)
    p.add_argument("--detail")
    p.set_defaults(fn=cmd_status)

    p = sub.add_parser("contract")
    p.add_argument("--worker", required=True)
    p.add_argument("--name", required=True)
    p.add_argument("--body", required=True)
    p.set_defaults(fn=cmd_contract)

    p = sub.add_parser("review")
    p.add_argument("--worker", required=True)
    p.add_argument("--id", required=True)
    p.add_argument("--body", required=True)
    p.set_defaults(fn=cmd_review)

    p = sub.add_parser("note")
    p.add_argument("--worker", required=True)
    p.add_argument("--kind", required=True)
    p.add_argument("--body", required=True)
    p.set_defaults(fn=cmd_note)

    p = sub.add_parser("journal")
    p.add_argument("--tail", type=int, default=200)
    p.set_defaults(fn=cmd_journal)

    p = sub.add_parser("show")
    p.add_argument("--worker", required=True)
    p.set_defaults(fn=cmd_show)

    p = sub.add_parser("snapshot")
    p.add_argument("--destination", required=True)
    p.set_defaults(fn=cmd_snapshot)

    args = parser.parse_args()
    return args.fn(args)


if __name__ == "__main__":
    raise SystemExit(main())
