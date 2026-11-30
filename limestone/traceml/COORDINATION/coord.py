#!/usr/bin/env python3
"""TraceML coordination bus.

Transport order:
  1. Unix-domain socket broker (default /mnt/warble/tempdir/opencode/traceml-ipc/broker.sock)
  2. Durable, atomic filesystem mailbox (<root>/mailbox/<recipient>/<seq>-<id>.json)

Every message is appended to <root>/messages.jsonl exactly once by the broker, or
by the sender when the mailbox fallback is used, so the log is the durable record.

Envelope (protocol version 1):
  {v, id, seq, sender, recipient, type, subject, body, refs, ts}

Types: proposal, dependency_request, progress, diagnostic, blocker, ack, decision.
"""

import argparse
import fcntl
import json
import os
import socket
import sys
import tempfile
import time
import uuid

ROOT = os.environ.get("TRACEML_IPC_ROOT", "/mnt/warble/tempdir/opencode/traceml-ipc")
SOCK = os.path.join(ROOT, "broker.sock")
LOG = os.path.join(ROOT, "messages.jsonl")
MAILBOX = os.path.join(ROOT, "mailbox")
SEQ = os.path.join(ROOT, "seq")
TYPES = {"proposal", "dependency_request", "progress", "diagnostic",
         "blocker", "ack", "decision"}
WORKERS = ["w1", "w2", "w3", "w4", "w5", "w6", "supervisor"]


def _ensure_dirs():
    os.makedirs(ROOT, mode=0o700, exist_ok=True)
    for path in (MAILBOX, SEQ):
        os.makedirs(path, mode=0o700, exist_ok=True)
    for worker in WORKERS:
        os.makedirs(os.path.join(MAILBOX, worker), exist_ok=True)


def next_seq(sender):
    """Monotonic per-sender sequence number, crash-safe via an exclusive lock."""
    _ensure_dirs()
    path = os.path.join(SEQ, sender)
    with open(path + ".lock", "a", encoding="utf-8") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            with open(path, encoding="utf-8") as handle:
                raw = handle.read().strip()
        except FileNotFoundError:
            raw = ""
        value = int(raw) + 1 if raw else 1
        _atomic_write(path, lambda handle: handle.write(str(value)))
    return value


def envelope(sender, recipient, kind, subject, body, refs=None):
    if kind not in TYPES:
        raise SystemExit(f"unknown message type: {kind}")
    if sender not in WORKERS or recipient not in WORKERS:
        raise SystemExit(f"unknown participant: {sender} -> {recipient}")
    return {
        "v": 1,
        "id": uuid.uuid4().hex,
        "seq": next_seq(sender),
        "sender": sender,
        "recipient": recipient,
        "type": kind,
        "subject": subject,
        "body": body,
        "refs": refs or [],
        "ts": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
    }


def _append_log(message):
    _ensure_dirs()
    line = json.dumps(message, sort_keys=True, ensure_ascii=False) + "\n"
    with open(LOG, "a+", encoding="utf-8") as handle:
        fcntl.flock(handle, fcntl.LOCK_EX)
        handle.seek(0)
        if any(item.get("id") == message["id"] for item in _messages(handle)):
            return
        handle.write(line)
        handle.flush()
        os.fsync(handle.fileno())
        fcntl.flock(handle, fcntl.LOCK_UN)


def _atomic_write(path, writer):
    directory = os.path.dirname(path)
    fd, temp = tempfile.mkstemp(prefix=".delivery-", dir=directory)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            writer(handle)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temp, path)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)
    dir_fd = os.open(directory, os.O_RDONLY)
    try:
        os.fsync(dir_fd)
    finally:
        os.close(dir_fd)


def _mailbox_deliver(message):
    """Atomic fallback delivery: write to a temp file, fsync, rename into place."""
    _ensure_dirs()
    name = f"{message['seq']:08d}-{message['id']}.json"
    path = os.path.join(MAILBOX, message["recipient"], name)
    _atomic_write(path, lambda handle: json.dump(message, handle, sort_keys=True, ensure_ascii=False))


def _broker_send(message):
    """Try the Unix-domain socket broker; return transport name or None."""
    if not os.path.exists(SOCK):
        return None
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as client:
            client.settimeout(2.0)
            client.connect(SOCK)
            client.sendall((json.dumps(message, sort_keys=True) + "\n").encode())
            reply = client.makefile("rb").readline()
        if not reply:
            return None
        response = json.loads(reply)
        return "socket" if response.get("ok") else None
    except (OSError, ValueError):
        return None


def send(message):
    transport = _broker_send(message)
    if transport is None:
        _append_log(message)
        _mailbox_deliver(message)
        transport = "mailbox"
    return transport


def _messages(handle):
    for line in handle:
        try:
            yield json.loads(line)
        except ValueError:
            continue


def _read_log():
    if not os.path.exists(LOG):
        return []
    with open(LOG, encoding="utf-8") as handle:
        fcntl.flock(handle, fcntl.LOCK_SH)
        unique = {message["id"]: message for message in _messages(handle)}
        return list(unique.values())


def inbox(worker, unread_only=False, mark=False):
    """Return messages for a worker, preferring the durable log and falling back
    to mailbox files when the log is unavailable."""
    messages = [m for m in _read_log() if m.get("recipient") == worker]
    seen = {m["id"] for m in messages}
    directory = os.path.join(MAILBOX, worker)
    if os.path.isdir(directory):
        for name in sorted(os.listdir(directory)):
            if not name.endswith(".json"):
                continue
            try:
                with open(os.path.join(directory, name), encoding="utf-8") as handle:
                    message = json.load(handle)
            except (OSError, ValueError):
                continue
            if message.get("id") not in seen:
                messages.append(message)
    if not unread_only and not mark:
        return messages
    _ensure_dirs()
    cursor_path = os.path.join(ROOT, f"read-{worker}.json")
    with open(cursor_path + ".lock", "a", encoding="utf-8") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            with open(cursor_path, encoding="utf-8") as handle:
                read = set(json.load(handle))
        except FileNotFoundError:
            read = set()
        if mark:
            _atomic_write(cursor_path, lambda handle: json.dump(sorted(read | {m["id"] for m in messages}), handle))
    if unread_only:
        messages = [m for m in messages if m["id"] not in read]
    return messages


def broker():
    _ensure_dirs()
    if os.path.exists(SOCK):
        os.unlink(SOCK)
    server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    server.bind(SOCK)
    os.chmod(SOCK, 0o600)
    server.listen(64)
    print(f"broker listening on {SOCK}", flush=True)
    while True:
        connection, _ = server.accept()
        with connection:
            try:
                connection.settimeout(5.0)
                with connection.makefile("rb") as stream:
                    line = stream.readline(65537)
                if len(line) > 65536:
                    raise ValueError("message exceeds 64 KiB")
                message = json.loads(line)
                if (message.get("v") != 1 or message.get("sender") not in WORKERS
                        or message.get("recipient") not in WORKERS or message.get("type") not in TYPES
                        or type(message.get("seq")) is not int or message["seq"] < 1
                        or uuid.UUID(hex=message["id"]).hex != message["id"]):
                    raise ValueError("invalid message envelope")
                _append_log(message)
                _mailbox_deliver(message)
                connection.sendall(b'{"ok":true}\n')
            except Exception as error:  # keep the broker alive
                try:
                    connection.sendall(
                        (json.dumps({"ok": False, "error": str(error)}) + "\n").encode())
                except OSError:
                    pass


def main(argv):
    parser = argparse.ArgumentParser(prog="coord")
    sub = parser.add_subparsers(dest="command", required=True)

    p_send = sub.add_parser("send")
    p_send.add_argument("--from", dest="sender", required=True)
    p_send.add_argument("--to", dest="recipient", required=True)
    p_send.add_argument("--type", dest="kind", required=True)
    p_send.add_argument("--subject", required=True)
    p_send.add_argument("--body", default="")
    p_send.add_argument("--ref", action="append", default=[])

    p_recv = sub.add_parser("recv")
    p_recv.add_argument("--as", dest="worker", required=True)
    p_recv.add_argument("--unread", action="store_true")
    p_recv.add_argument("--mark", action="store_true")
    p_recv.add_argument("--json", action="store_true")

    p_log = sub.add_parser("log")
    p_log.add_argument("--json", action="store_true")
    p_log.add_argument("--limit", type=int, default=0)

    sub.add_parser("broker")

    args = parser.parse_args(argv)
    if args.command == "send":
        message = envelope(args.sender, args.recipient, args.kind,
                           args.subject, args.body, args.ref)
        transport = send(message)
        print(json.dumps({"id": message["id"], "seq": message["seq"],
                          "transport": transport}))
        return 0
    if args.command == "recv":
        if args.worker not in WORKERS:
            parser.error(f"unknown participant: {args.worker}")
        messages = inbox(args.worker, args.unread, args.mark)
        if args.json:
            print(json.dumps(messages, indent=2, ensure_ascii=False))
        else:
            for message in messages:
                print(f"[{message['seq']:>4}] {message['ts']} "
                      f"{message['sender']}->{message['recipient']} "
                      f"{message['type']}: {message['subject']}")
                if message.get("body"):
                    for line in str(message["body"]).splitlines():
                        print(f"       {line}")
        return 0
    if args.command == "log":
        messages = _read_log()
        if args.limit:
            messages = messages[-args.limit:]
        if args.json:
            print(json.dumps(messages, indent=2, ensure_ascii=False))
        else:
            for message in messages:
                print(f"{message['seq']:>4} {message['sender']}->{message['recipient']} "
                      f"{message['type']}: {message['subject']}")
        return 0
    if args.command == "broker":
        broker()
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
