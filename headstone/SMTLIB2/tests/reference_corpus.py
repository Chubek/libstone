"""Check single-query SMT-LIB benchmarks: python3 reference_corpus.py CLI DIRECTORY."""
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import sys


def check(path):
    source = path.read_bytes()
    statuses = re.findall(rb"\(set-info\s+:status\s+(sat|unsat)\s*\)", source)
    if len(statuses) != 1:
        return "missing or ambiguous reference status"
    try:
        result = subprocess.run([sys.argv[1], "--strict"], input=source, capture_output=True,
                                timeout=10)
    except subprocess.TimeoutExpired:
        return "timeout"
    response = result.stdout.strip()
    if result.returncode == 0 and response == statuses[0]:
        return "matched"
    if result.returncode == 0 and response == b"unknown":
        return "unknown"
    print(f"{path}: exit {result.returncode}: {response[:200]!r}", file=sys.stderr)
    return "unexpected response"


files = sorted(Path(sys.argv[2]).rglob("*.smt2"))
if not files:
    sys.exit("no benchmarks found")
with ThreadPoolExecutor(4) as workers:
    counts = Counter(workers.map(check, files))
print(len(files), dict(sorted(counts.items())))
sys.exit(bool(counts["unexpected response"] or counts["missing or ambiguous reference status"]))
