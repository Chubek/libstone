"""Real ELF/LMDB/NNG/Termscript/libshell integration, no network or root required."""
import argparse
import hashlib
import os
import pty
import select
import signal
import termios
from pathlib import Path
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args()
    build, source = args.build.resolve(), args.source.resolve()
    ctl = build / "termbox/termboxctl"
    driver = build / "bin/termscript"
    shell = build / "termbox/libshell/cli/libsh"
    with tempfile.TemporaryDirectory(prefix="termbox-test-") as temporary:
        base = Path(temporary)
        sessions = base / "sessions"
        sessions.mkdir()
        env = dict(os.environ, TERMBOX_DIRECTORY=str(base / "bundles"),
                   TERMBOX_ENDPOINT=f"ipc://{base}/server.sock",
                   TERMBOX_RUNTIME=str(build / "termbox/termbox"),
                   TERMBOX_SCRIPTS=str(source), TERMBOX_TERMSCRIPT=str(driver),
                   TERMBOX_SHELL=str(shell), TMPDIR=str(sessions),
                   PATH=f"{ctl.parent}:{os.environ.get('PATH', '')}")

        def run(*command, ok=True, input=None, environment=None):
            result = subprocess.run([str(x) for x in command], env=environment or env,
                                    input=input, text=True, capture_output=True, timeout=45)
            assert (result.returncode == 0) == ok, (command, result.returncode, result.stdout, result.stderr)
            return result

        # The CLI expects --store after the service family, as with dombuild.
        def environment(*command):
            return run(build / "dombuildctl", "env", *command, "--store", base / "store")

        environment("create", "work")
        root = Path(environment("root", "work").stdout.strip())
        (root / "snapshot.txt").write_text("original snapshot\n")
        server = subprocess.Popen([str(build / "termbox/termbox-server")], env=env,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        children = []
        try:
            for _ in range(100):
                if (base / "server.sock").exists():
                    break
                assert server.poll() is None, server.communicate()
                time.sleep(0.02)
            assert run(ctl, "instances").stdout.strip() == "OK"
            backends = ["vm", "c"] + (["native"] if args.native else [])
            env_script = base / "environment.tsc"
            env_script.write_text('''const E = G:load "std.env";
E:set "TERMBOX_ENV_TEST" "value";
const value = E:get "TERMBOX_ENV_TEST";
if G:eq value "value" do else G:die "env set/get"; end
E:unset "TERMBOX_ENV_TEST";
const fallback = E:get "TERMBOX_ENV_TEST" "fallback";
if G:eq fallback "fallback" do else G:die "env unset/fallback"; end
const present = E:has "TERMBOX_ENV_TEST";
if present do G:die "env has"; end
G:puts "env OK";
''')
            assert "env OK" in run(driver, env_script).stdout
            for backend in backends:
                run(ctl, "compile", "work", backend, "--store", base / "store", "--backend", backend)
                elf = base / "bundles" / backend
                assert elf.read_bytes().startswith(b"\x7fELF")
                digest = hashlib.sha256(elf.read_bytes()).hexdigest()
                run(ctl, "compile", "work", backend, "--store", base / "store", ok=False)
                assert hashlib.sha256(elf.read_bytes()).hexdigest() == digest
                (root / "snapshot.txt").write_text("changed source\n")
                result = run(ctl, "launch", backend, input="cat snapshot.txt\nexit\n")
                assert "original snapshot" in result.stdout, result
                assert not list(sessions.iterdir()), list(sessions.iterdir())
                (root / "snapshot.txt").write_text("original snapshot\n")
                # Both compiled frontends must be valid executables. A missing
                # display must fail explicitly rather than silently go inline.
                headless = dict(env, DISPLAY="")
                run(ctl, "launch", backend, "--window", environment=headless, ok=False)
            assert set(run(ctl, "list").stdout.split()) == set(backends)
            environment("termbox", "work", "service-api", "--backend", "vm")
            assert "service-api" in run(ctl, "list").stdout

            # Single-writer endpoint ownership: a second server must be refused
            # rather than silently splitting clients onto a new socket inode.
            second = subprocess.run([str(build / "termbox/termbox-server")], env=env,
                                    capture_output=True, text=True, timeout=20)
            assert second.returncode == 1 and "already owns" in second.stderr, second
            assert run(ctl, "instances").stdout.strip() == "OK"

            # Catalogue entries must resolve only to executables in this directory.
            elf = base / "bundles/service-api"
            original = elf.read_bytes()
            # A truncated image stays a resolvable regular file; only execution
            # and trailer validation can reject it.
            elf.write_bytes(b"")
            run(ctl, "launch", "service-api", ok=False)
            elf.write_bytes(original)
            elf.chmod(0o755)
            # These make the catalogue entry itself unusable.
            for mutate in (lambda p: p.unlink(), lambda p: p.chmod(0o600),
                           lambda p: (p.unlink(), p.mkdir())):
                mutate(elf)
                run(ctl, "launch", "service-api", ok=False)
                run(ctl, "remove", "service-api", ok=False)
                if elf.is_dir():
                    elf.rmdir()
                elf.write_bytes(original)
                elf.chmod(0o755)
            run(ctl, "launch", "service-api", input="exit\n")
            assert run(ctl, "remove", "service-api").stdout.strip() == str(base / "bundles/service-api")
            assert not (base / "bundles/service-api").exists()
            assert "service-api" not in run(ctl, "list").stdout
            run(ctl, "remove", "service-api", ok=False)
            # LMDB cursors are key-ordered, not insertion-ordered.
            assert sorted(run(ctl, "list").stdout.split()) == sorted(backends)
            # Failed operations must not touch the published catalogue.
            published = {name: (base / "bundles" / name).read_bytes() for name in backends}
            run(ctl, "compile", "work", "../escape", "--store", base / "store", ok=False)
            run(ctl, "compile", "missing", "bad", "--store", base / "store", ok=False)
            run(ctl, "compile", "work", "bad", "--store", base / "store", "--backend", "unknown", ok=False)
            run(ctl, "compile", "work", "bad", "--store", base / "store", "--backend", "c",
                environment=dict(env, TERMBOX_SCRIPTS=str(base / "absent")), ok=False)
            run(ctl, "compile", "work", "bad", "--store", base / "nowhere", ok=False)
            run(ctl, "compile", "work", "bad", "--store", base / "store", "--directory", root, ok=False)
            run(ctl, "list", "--window", ok=False)
            run(ctl, "send", "id", "msg", "--store", base / "store", ok=False)
            run(ctl, "list", "--backend", "vm", ok=False)
            run(ctl, "receive", ok=False)
            run(ctl, "launch", "missing", ok=False)
            assert not (base / "bundles/bad").exists()
            assert {name: (base / "bundles" / name).read_bytes() for name in backends} == published
            assert sorted(run(ctl, "list").stdout.split()) == sorted(backends)
            assert not list(sessions.iterdir()), list(sessions.iterdir())
            # A relative or non-ipc endpoint is refused before any dial.
            run(ctl, "instances", environment=dict(env, TERMBOX_ENDPOINT="tcp://127.0.0.1:1"), ok=False)
            run(ctl, "instances", environment=dict(env, TERMBOX_ENDPOINT="ipc://relative.sock"), ok=False)

            # Real controlling TTY: foreground handoff, command input and TTY
            # restoration must work without any DISPLAY.
            pid, master = pty.fork()
            if pid == 0:
                os.execve(str(ctl), [str(ctl), "launch", "vm"], env)
            before = termios.tcgetattr(master)
            output = b""
            try:
                deadline = time.monotonic() + 10
                while b"libsh>" not in output and time.monotonic() < deadline:
                    if select.select([master], [], [], 0.1)[0]:
                        output += os.read(master, 4096)
                assert b"libsh>" in output, output
                os.write(master, b"printf 'pty-session-ok\\n'\nexit\n")
                while time.monotonic() < deadline:
                    if select.select([master], [], [], 0.1)[0]:
                        try:
                            data = os.read(master, 4096)
                        except OSError:
                            break
                        if not data:
                            break
                        output += data
                assert b"pty-session-ok" in output, output
                waited, status = os.waitpid(pid, os.WNOHANG)
                assert waited == pid and os.waitstatus_to_exitcode(status) == 0, (waited, status, output)
                pid = 0
                assert termios.tcgetattr(master) == before
            finally:
                if pid:
                    os.kill(pid, signal.SIGTERM)
                    os.waitpid(pid, 0)
                os.close(master)

            # Payload and metadata corruption are rejected before extraction.
            original = (base / "bundles/vm").read_bytes()
            for label, offset in (("payload", -201), ("name", -168), ("length", -192)):
                bad = bytearray(original)
                bad[offset] ^= 1
                path = base / f"corrupt-{label}"
                path.write_bytes(bad)
                path.chmod(0o700)
                run(path, ok=False)
                assert not list(sessions.iterdir())

            # Two independent instances of the same ELF, bidirectional mailboxes.
            for _ in range(2):
                children.append(subprocess.Popen([str(base / "bundles/vm")], env=env,
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True))
            ids = []
            for _ in range(100):
                ids = run(ctl, "instances").stdout.splitlines()[1:]
                if len(ids) == 2:
                    break
                time.sleep(0.05)
            assert len(ids) == 2, ids
            for sender, receiver in ((ids[0], ids[1]), (ids[1], ids[0])):
                message = f"from {sender}: spaces; $() and\nnewlines"
                run(ctl, "send", receiver, message)
                assert run(ctl, "receive", receiver).stdout == f"OK\n{message}\n"
                assert run(ctl, "receive", receiver).stdout == "OK\n"
            run(ctl, "send", "unknown", "hello", ok=False)
            run(ctl, "send", ids[0], "x" * 8193, ok=False)
            for _ in range(64):
                run(ctl, "send", ids[0], "bounded")
            run(ctl, "send", ids[0], "overflow", ok=False)
            for _ in range(64):
                run(ctl, "receive", ids[0])
            # Termination must reap the frontend and remove session data.
            children[0].terminate()
            children[0].communicate(timeout=10)
            assert children[0].returncode != 0
            children[1].communicate("exit\n", timeout=10)
            assert children[1].returncode == 0
            assert run(ctl, "instances").stdout == "OK\n"
            assert not list(sessions.iterdir())
            print(f"PASS: {', '.join(backends)} ELF snapshots, catalogue, corruption, IPC, cleanup")
        finally:
            for child in children:
                if child.poll() is None:
                    child.terminate()
                    child.communicate(timeout=10)
            server.terminate()
            server.communicate(timeout=10)


if __name__ == "__main__":
    main()
