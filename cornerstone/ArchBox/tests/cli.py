import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(argv, cwd, env):
    return subprocess.run(argv, cwd=cwd, env=env, text=True, capture_output=True, timeout=10)


def expect(result, code, output=""):
    assert result.returncode == code, (result.args, result.returncode, result.stderr)
    assert output in result.stdout, (result.args, result.stdout)


def config(archbox, project, env):
    local = project / ".archbox"
    expect(run([archbox, "init", "--local"], project, env), 0)
    assert (local / "script.lua").is_file()
    assert (local / "extensions" / "example.lua").is_file()
    assert (local / "plugins").is_dir()
    local_config = local / "ArchBox.conf"
    local_config.write_text("network = \"host\"\nscript = \"script.lua\"\n")
    expect(run([archbox, "init", "--local"], project, env), 0)
    assert "network = \"host\"" in local_config.read_text()

    home = Path(env["ARCHBOX_HOME"])
    (home / "ArchBox.conf").write_text("network = \"none\"\n")
    (project / "ArchBox.conf").write_text("network = \"filter\"\n")
    (local / "script.lua").write_text('require("larchbox").set_network("invalid")\n')
    subdirectory = project / "nested"
    subdirectory.mkdir()
    result = run([archbox, "/bin/true"], subdirectory, env)
    expect(result, 125)
    assert "script.lua" in result.stderr
    assert "network mode must" in result.stderr

    local_config.write_text("unknown_key = true\n")
    result = run([archbox, "/bin/true"], subdirectory, env)
    expect(result, 125)
    assert "unknown_key" in result.stderr


def plugins(archbox, project, env, valid, dependency_only, data_symbol):
    expect(run([archbox, "init", "--local"], project, env), 0)
    local = project / ".archbox"
    for path in (valid, dependency_only, data_symbol):
        plugin = Path(path)
        shutil.copyfile(plugin, local / "plugins" / plugin.name)
        (local / "ArchBox.conf").write_text(f'plugins = {{ "{plugin.name}" }}\n')
        result = run([archbox, "/bin/true"], project, env)
        expect(result, 125)
        assert f"native plugin '{plugin.name}'" in result.stderr, result.stderr
        if path == valid:
            assert "test plugin entry reached" in result.stderr, result.stderr
        else:
            assert "archbox_plugin_configure_v1" in result.stderr, result.stderr
            assert "test plugin entry reached" not in result.stderr, result.stderr


def launch(archbox, project, env):
    unshare = shutil.which("unshare")
    if unshare is None or run([unshare, "-Urmpf", "--mount-proc", "true"], project, env).returncode:
        print("Linux user, mount and PID namespaces unavailable")
        return 77

    local = project / ".archbox"
    expect(run([archbox, "init", "--local"], project, env), 0)
    home = Path(env["ARCHBOX_HOME"])
    (home / "ArchBox.conf").write_text(
        'network = "host"\nenvironment = { "ARCHBOX_VALUE=home" }\n'
    )
    (project / "ArchBox.conf").write_text('environment = { "ARCHBOX_VALUE=root" }\n')
    (local / "ArchBox.conf").write_text(
        'network = "none"\nscript = "script.lua"\nextensions = { "example.lua" }\n'
    )
    (local / "script.lua").write_text(
        'local box = require("larchbox")\nbox.set_env("ARCHBOX_SCRIPT", "config")\n'
    )
    (local / "extensions" / "example.lua").write_text(
        'larchbox.set_env("ARCHBOX_SCRIPT", "extension")\n'
    )
    result = run([archbox, "--", "/bin/sh", "-c",
                  'printf "%s\\n" "$1" "$ARCHBOX_VALUE" "$ARCHBOX_SCRIPT"; exit 37',
                  "sh", "argument with spaces"], project, env)
    expect(result, 37, "argument with spaces\nroot\nextension\n")
    expect(run([archbox, "/bin/sh", "-c", "kill -TERM $$"], project, env), 143)
    expect(run([archbox, "./missing-command"], project, env), 127)
    unreadable = project / "not-executable"
    unreadable.write_text("test data\n")
    unreadable.chmod(0o644)
    expect(run([archbox, "./not-executable"], project, env), 126)
    expect(run([archbox, sys.executable, "-c", """
import errno
import socket

for address in ((), (socket.AF_UNIX, socket.SOCK_DGRAM)):
    try:
        if address:
            socket.socketpair(*address)
        else:
            socket.socket()
    except OSError as error:
        assert error.errno == errno.EAFNOSUPPORT
    else:
        raise AssertionError("restricted socket operation unexpectedly succeeded")
a, b = socket.socketpair()
a.send(b"local")
assert b.recv(5) == b"local"
"""], project, env), 0)
    return 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="archbox-test-") as directory:
        root = Path(directory)
        project = root / "project"
        home = root / "home"
        project.mkdir()
        home.mkdir()
        environment = dict(os.environ, ARCHBOX_HOME=str(home))
        test = {"config": config, "launch": launch, "plugins": plugins}[sys.argv[2]]
        sys.exit(test(sys.argv[1], project, environment, *sys.argv[3:]))
