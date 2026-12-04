# `scripts/` — manifest tooling

`MANIFEST.yaml` at the repository root is the single source of truth for the
libstone subsystem inventory. It is fully machine-readable and declares its
entire tag vocabulary up front in `tag_registry`. These scripts only **read** it;
nothing here regenerates it.

Subsystem IDs are stable repository-relative names. A component's `parent`
names its top-level subsystem. Tags with `cardinality: one` take one value;
tags with `cardinality: many` take a nonempty list of distinct values. The
`path`, `entrypoint`, `docs`, and `completion.evidence` fields refer to checkout
paths. Usage examples are descriptive and are never executed by these scripts.

## Requirements

- Python 3.8+
- PyYAML (`python3 -m pip install pyyaml`)

## Tools

### `manifest.py`

Validate, query and export the manifest. Run `python3 scripts/manifest.py --help`
for full options.

| Command | Purpose |
| --- | --- |
| `validate` | Check schema, tag vocabulary, references and declared paths. CI-friendly exit codes (0 valid / 1 invalid). |
| `list` | Filter subsystems by tag and print as ids, a table, JSON or YAML. |
| `show ID` | Print one subsystem in full. |
| `tags` | Print the declared tag vocabulary. |
| `stats` | Count subsystems grouped by each tag dimension. |
| `graph` | Emit the dependency graph as Graphviz DOT or JSON. |

Examples:

```sh
python3 scripts/manifest.py validate
python3 scripts/manifest.py validate --strict-paths --json
python3 scripts/manifest.py list --tag status=functional --tag scope=root
python3 scripts/manifest.py list --domain binary-tooling --format table
python3 scripts/manifest.py stats --json
python3 scripts/manifest.py graph --format dot -o subsystems.dot
python3 scripts/manifest.py show cornerstone/Archon
```

`validate` distinguishes **errors** (contract violations: unknown tags, broken
references, duplicate ids, missing required dimensions) from **warnings**
(declared filesystem paths that are absent in a partial checkout). Use
`--strict-paths` to promote path warnings to errors. It is the recommended CI
gate.

### `manifest_to_markdown.py`

Render a GitHub-flavoured Markdown subsystem table (and a tag-vocabulary legend)
from the manifest. Useful for a CI job summary or a checked-in component index.

```sh
python3 scripts/manifest_to_markdown.py --scope root -o SUBSYSTEMS.md
python3 scripts/manifest_to_markdown.py >> "$GITHUB_STEP_SUMMARY"
```
