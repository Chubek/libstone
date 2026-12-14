"""Audit guide stamps against this scaffold using the repository skill's slug mapping."""
import csv
from pathlib import Path
import subprocess
import sys

project = Path(__file__).resolve().parents[1]
root = project.parents[1]
guide = root / ".opencode/skills/postscript-to-ccamr/scripts/guide.py"
output = subprocess.check_output([sys.executable, str(guide), "--audit"], cwd=root, text=True)
rows = csv.DictReader(output.splitlines(), delimiter="\t")
writer = csv.DictWriter(sys.stdout, fieldnames=rows.fieldnames, delimiter="\t")
writer.writeheader()
for row in rows:
    module = project / "Commands" / Path(row["output"]).name
    source = f".aux/sources-of-truth/postscript-guide/commands/references/{row['slug']}/index.html"
    stamp = f"-- Guide: {source} sha256={row['sha256']}"
    row["output"] = module.relative_to(root).as_posix()
    row["status"] = "missing"
    if module.is_file():
        with module.open(encoding="utf-8") as stream:
            row["status"] = "matched" if stream.readline().rstrip() == stamp else "review"
    writer.writerow(row)
