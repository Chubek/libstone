#!/usr/bin/env python3
"""Check bundled libraries through the CLI and replay every exported artifact."""
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    exe, foundation, *sources = sys.argv[1:]

    def run(*args):
        subprocess.run([exe, *map(str, args)], check=True, timeout=60)

    with tempfile.TemporaryDirectory() as temp:
        output = Path(temp) / "checked"
        if foundation == "DTT":
            run("dependent", "--out", output, *sources)
            artifacts = sorted([*output.glob("*.fsd"), *output.glob("*.fhi")])
            if not artifacts:
                raise AssertionError("no dependent artifacts exported")
            for artifact in artifacts:
                run("dtt", artifact)
        else:
            check_policy = ["--intuitionistic"] if foundation == "IHOL" else []
            replay_policy = ["--no-classical"] if foundation == "IHOL" else []
            run("check", *check_policy, "--out", output, *sources)
            proofs = sorted(output.glob("*.fsp"))
            if not proofs:
                raise AssertionError("no HOL proofs exported")
            for proof in proofs:
                run("replay", *replay_policy, proof.with_suffix(".fst"), proof)


if __name__ == "__main__":
    main()
