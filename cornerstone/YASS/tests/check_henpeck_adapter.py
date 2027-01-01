#!/usr/bin/env python3
"""Exercise frozen-query admission and the optional real ChickenML host."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile


root = Path(__file__).resolve().parents[1]
yass, parser = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
native_env = dict(os.environ)
native_env.pop("YASS_CHICKENML_PARSER", None)


def run(*args, env=native_env, error=None):
    result = subprocess.run(
        [str(arg) for arg in args], cwd=root, env=env, text=True,
        capture_output=True, timeout=180,
    )
    if error is None:
        assert result.returncode == 0, (args, result.stderr, result.stdout)
    else:
        assert result.returncode != 0 and error in result.stderr, (args, result.stderr)


with tempfile.TemporaryDirectory(prefix="yass-henpeck-") as directory:
    temp = Path(directory)
    generated = temp / "generated"
    run(yass, "generate", root / "profiles/ProtocolGen.yass", generated)
    generator = generated / "ProtocolGen"
    original = (root / "examples/protocol.sl").read_text()

    # Track invocation while still passing the actual source to Shiba30.
    calls = temp / "calls"
    tracked_parser = temp / "tracked-parser"
    tracked_parser.write_text(
        "#!/usr/bin/env python3\n"
        "import os\n"
        f"with open({str(calls)!r}, 'a') as log:\n"
        "    log.write('called\\n')\n"
        f"os.execv({str(parser)!r}, [{str(parser)!r}])\n"
    )
    tracked_parser.chmod(0o700)
    chicken_env = dict(native_env, YASS_CHICKENML_PARSER=str(tracked_parser))
    query = temp / "query.sl"
    query.write_text("; canonicalized comment\n" + original.replace("(a false", "(a \n false"))
    chicken = temp / "chicken"
    run(generator, "synthesize", query, chicken, env=chicken_env)
    assert calls.read_text() == "called\n"
    run(generator, "replay", query, chicken, env=chicken_env)
    assert calls.read_text() == "called\n"
    run(generator, "replay", query, chicken)

    # An unavailable optional parser falls back to native proof production.
    fallback = temp / "fallback"
    run(generator, "synthesize", query, fallback, env=dict(
        native_env, YASS_CHICKENML_PARSER=str(temp / "missing-parser"),
    ))
    run(generator, "replay", query, fallback)
    assert (fallback / "candidate.txt").read_bytes() == (chicken / "candidate.txt").read_bytes()
    # This fixture has a split certificate distinct from the native fallback.
    # Calling the parser and then silently falling back is not a passing test.
    assert (fallback / "candidate.fsp").read_bytes() != (chicken / "candidate.fsp").read_bytes()

    for text, error in [
        (original.replace("(a false", "(false a"), "grammar differs from frozen plan"),
        (original.replace("(check-synth)", "(constraint (= 1 1))\n(check-synth)"),
         "supports Bool and bitvectors up to 32 bits"),
        (original.replace("(check-synth)", "(assume false)\n(check-synth)"),
         "assumptions unsatisfiable or unknown"),
    ]:
        query.write_text(text)
        refused = temp / "refused"
        run(generator, "synthesize", query, refused, env=chicken_env, error=error)
        assert not refused.exists()
    assert calls.read_text() == "called\n"

print("ChickenML tactic, independent replay, fallback and frozen grammar admission passed")
