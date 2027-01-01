#!/usr/bin/env python3
"""Generate, synthesize, and replay a self-contained SemaSynth specification."""

import argparse
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent
YASS = ROOT / "../../cornerstone/YASS/build/yass-native"
SOURCE_LIMIT = 65536


def sygus_lines(text):
    # Henpeck ends a semicolon comment only at LF, including in CRLF files.
    return ["sygus " + " ".join(line.split()) for line in text.split("\n") if line.strip()]


def render_profile(body, limit):
    template = (ROOT / "SemaSynth.yass.in").read_text(encoding="ascii")
    return template.replace("@limit@", str(limit)).replace("@body@", body)


def synthesize(specification, yass, out):
    with specification.open("rb") as source:
        contents = source.read(SOURCE_LIMIT + 1)
    if len(contents) > SOURCE_LIMIT:
        raise ValueError("specification exceeds the YASS input limit (64 KiB)")
    text = contents.decode("ascii")
    if any((byte < 32 and byte not in b"\t\r\n") or byte == 127 for byte in contents):
        raise ValueError("specification contains an unsupported control character")
    body = "\n".join(sygus_lines(text))
    if not body:
        raise ValueError("specification is empty")
    profile_text = render_profile(body, limit=20000)
    if len(profile_text) > SOURCE_LIMIT:
        raise ValueError("wrapped profile exceeds the YASS input limit (64 KiB)")

    yass = yass.resolve(strict=True)
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="semsyn-", dir=out))
    print(f"SemaSynth run: {work}", flush=True)

    query = work / "input.semsyn"
    query.write_bytes(contents)
    profile = work / "profile.yass"
    profile.write_text(profile_text, encoding="ascii")
    generator = work / "generator"
    subprocess.run([yass, "generate", profile, generator], check=True)
    executable = generator / "SemaSynth"
    proof = work / "proof"
    subprocess.run([executable, "synthesize", query, proof], check=True)
    subprocess.run([executable, "replay", query, proof], check=True)
    print((proof / "candidate.txt").read_text(encoding="ascii"), end="")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("specification", type=Path)
    parser.add_argument("--yass", type=Path, default=YASS)
    parser.add_argument("--out", type=Path, default=ROOT / "build")
    args = parser.parse_args()
    try:
        synthesize(args.specification, args.yass, args.out)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"SemaSynth: {error}\n")


if __name__ == "__main__":
    main()
