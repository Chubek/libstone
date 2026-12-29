# Reproducible local theory projects and editor integration

Install Henpeck normally; `henpeck-tool` is installed in the same bin directory.
It requires Python 3.10+ and uses the actual native Henpeck executable for
checking, not a second proof checker. The executable is selected by the
operator (`--engine`), never by a project file.

## Lock and build

A directory containing the ordered local theory dependencies defines
`henpeck.json`:

    {"format":"henpeck-project/1","foundation":"IHOL",
     "modules":["Logic.hen","Main.hen"]}

    henpeck-tool lock
    henpeck-tool build --out checked

The canonical JSON lock binds the exact manifest bytes, ordered module paths,
source byte lengths and SHA-256 digests, foundation and checker executable
SHA-256. A changed input or executable prevents locked build. The lock's
`bytes` fields are JSON integers. Regenerate intentionally with
`henpeck-tool lock --replace`. Every input must be a
normalized relative `.hen` path under the manifest directory; absolute paths,
traversal, symlinks, duplicate modules and project-defined executables are
rejected. Native checker source import order and axiom-denial policy remain
in force.

The build snapshots the exact validated source bytes, checks all modules in
dependency order and publishes the new directory only after successful native
checking. It never replaces an existing directory. The resulting FST/FSP1
pairs are independently replayable. This is a local content lock, not a
remote package resolver, complete binary reproducibility claim or operating
system sandbox. Pin the toolchain and linked libraries separately if needed.

## Language Server Protocol

Configure your editor to launch `henpeck-tool lsp` over standard input/output,
with the native `henpeck` binary on PATH. The server implements JSON-RPC
framing, initialize/shutdown/exit, incremental synchronization
(`textDocumentSync.change: 2`) and versioned `publishDiagnostics` for
HOL/IHOL and DTT. Checks use the native parser, elaborator and prover.

- A change batch applies in array order. Each range uses zero-based UTF-16
  positions in the text produced by the previous edit. LF, CRLF and bare CR
  are line endings. A character beyond the line clamps to its end. A range
  cannot split a surrogate pair; if supplied, `rangeLength` must match the
  number of replaced UTF-16 units, including line endings.
- Revisions must increase while a document is open; gaps are allowed.
  Stale/duplicate changes and duplicate opens are ignored. Full replacements
  (`{"text":"..."}` without a range) still work. A rejected newer batch
  publishes an edit diagnostic without checking any partial result. To
  recover, send a newer batch starting with full text, or close and reopen.
- Open buffers for modules in the root's `henpeck.json` overlay the ordered
  project sources, using the manifest's foundation. Other documents are
  checked in isolation. An out-of-sync buffer blocks its project check.
  Closing clears that document's diagnostics and rechecks open project
  buffers using the closed module's on-disk source.
- Messages and open documents are each limited to 2 MiB, and the total open
  text limit is 64 MiB. A batch has at most 256 changes, with a 32 MiB cap
  on the sum of pre-edit document sizes for ranged edits. Native checker
  wall time and output are also bounded. The server does not load project
  plugins; the configured native executable is trusted.

Neovim configuration example:

    vim.api.nvim_create_autocmd("FileType", {
      pattern = { "henpeck" },
      callback = function()
        vim.lsp.start({
          name = "henpeck",
          cmd = { "henpeck-tool", "lsp" },
          root_dir = vim.fs.root(0, { "henpeck.json", ".git" })
        })
      end
    })
    vim.filetype.add({ extension = { hen = "henpeck", hdt = "henpeck" } })

Each accepted revision triggers synchronous native checking. Incremental
proof checking, completion, semantic tokens, goto-definition and multi-root
workspace folders are not implemented.

## Regression test

| Profile | Status | Regression |
|---|---|---|
| Ordered local lock and native checker snapshots | IMPLEMENTED | Lock drift and independent artifact replay |
| Incremental UTF-16 edits and native diagnostics | IMPLEMENTED | Edit order, malformed ranges, bounds, revision recovery and project overlays |

With the native `henpeck` target built in a CMake directory with testing
enabled, run `ctest --test-dir <build-dir> -R '^henpeck\.tooling$' --output-on-failure`.
