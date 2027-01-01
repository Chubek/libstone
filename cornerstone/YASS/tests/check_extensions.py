#!/usr/bin/env python3
"""Exercise provider pins and optional CCAMR expansion at the CLI boundary."""
import argparse
from pathlib import Path
import subprocess
import tempfile


args = argparse.ArgumentParser(description=__doc__)
args.add_argument("yass", type=Path)
args.add_argument("--without-ccamr", action="store_true")
args.add_argument("--pipeline", type=Path)
options = args.parse_args()
yass = options.yass.resolve()
root = Path(__file__).resolve().parents[1]


def run(*command, error=None):
    result = subprocess.run(command, cwd=root, capture_output=True, text=True, timeout=180)
    if error is None:
        assert result.returncode == 0, (command, result.stderr, result.stdout)
    else:
        assert result.returncode != 0 and error in result.stderr, (
            command, result.stderr, result.stdout
        )
    return result.stdout


with tempfile.TemporaryDirectory(prefix="yass-extensions-") as tmp:
    directory = Path(tmp)
    profile = directory / "profile.yass"
    script = directory / "expand.lua"
    target = directory / "generator"
    pinned_target = directory / "pinned"
    source = (root / "profiles" / "ProtocolGen.yass").read_text()
    sdk_pin = "requires sdk myorg.protocol-sdk 2.4.0"
    native_pin = "requires tourchstone dynload kernels.millstone.popcount 1.0.0"
    pinned = source.replace("arch portable\n", f"arch portable\n{native_pin}\n{sdk_pin}\n")
    profile.write_text(pinned)
    run(yass, "generate", profile, pinned_target)
    frozen_pins = (pinned_target / "profile.yass").read_text()
    assert f"{sdk_pin}\n{native_pin}\n" in frozen_pins
    assert "profile.yass" in (pinned_target / "SHA256SUMS").read_text()
    assert run(pinned_target / "ProtocolGen", "requirements") == f"{sdk_pin}\n{native_pin}\n"

    script.write_text('return (string.gsub(yass_seed, "false", "true"))\n')
    word = (root / "profiles" / "UnaryGen.yass").read_text()
    word = word.replace("arch portable\n", f"arch portable\n{sdk_pin}\n")
    profile.write_text(word)
    word_target = directory / "word"
    run(yass, "generate", profile, word_target)
    assert sdk_pin in (word_target / "profile.yass").read_text()
    assert run(word_target / "UnaryGen", "requirements") == f"{sdk_pin}\n"
    profile.write_text(word.replace("arch portable\n", "arch portable\nexpand ccamr\n"))
    run(yass, "generate", profile, target, "--ccamr-profile", script,
        error="expand ccamr requires the joint_sygus domain")
    assert not target.exists()

    profile.write_text(pinned)
    run(yass, "generate", profile, target, "--ccamr-profile", script,
        error="--ccamr-profile requires expand ccamr")
    assert not target.exists()

    profile.write_text(pinned.replace(sdk_pin, f"{sdk_pin}\n{sdk_pin}"))
    run(yass, "generate", profile, target, error="duplicate requirement")
    profile.write_text(pinned.replace("2.4.0", "02.4.0"))
    run(yass, "generate", profile, target, error="expected exact MAJOR.MINOR.PATCH")
    profile.write_text(pinned.replace("arch portable\n", "arch portable\nexpand ccamr\n"))
    run(yass, "generate", profile, target, error="requires --ccamr-profile FILE")
    assert not target.exists()

    if options.without_ccamr:
        run(yass, "generate", profile, target, "--ccamr-profile", script,
            error="CCAMR profile expansion is unavailable")
        assert not target.exists()
    else:
        for code, error in [
            ("return 42", "must return a string"),
            ("while true do end", "instruction budget"),
            ('return "\\000"', "invalid byte in CCAMR SyGuS output"),
            ('return string.rep("a\\n", 12000)', "output exceeds size limit"),
            ('return "(check-synth)"', "incomplete joint SyGuS program"),
        ]:
            script.write_text(code)
            run(yass, "generate", profile, target, "--ccamr-profile", script, error=error)
            assert not target.exists()

        script.write_text('return (string.gsub(yass_seed, "false", "true"))\n')
        pipeline = ["--pipeline", options.pipeline] if options.pipeline else []
        run(yass, "generate", profile, target, "--ccamr-profile", script, *pipeline)
        frozen = (target / "profile.yass").read_text()
        assert frozen == frozen_pins.replace("false", "true")
        assert (target / "plan.hgp").read_bytes() != (pinned_target / "plan.hgp").read_bytes()
        assert "expand ccamr" not in frozen and str(script) not in frozen
        script.unlink()

        original = root / "examples" / "protocol.sl"
        transformed = directory / "expanded.sl"
        transformed.write_text(original.read_text().replace("false", "true"))
        binary = target / "ProtocolGen"
        proof = directory / "proof"
        run(binary, "synthesize", original, proof, error="grammar differs from frozen plan")
        assert not proof.exists()
        run(binary, "synthesize", transformed, proof)
        run(binary, "replay", transformed, proof)

print("YASS extension checks passed")
