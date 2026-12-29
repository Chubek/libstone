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
SHA-256. A changed input or executable prevents locked build. Regenerate
intentionally with `henpeck-tool lock --replace`. Every input must be a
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
framing, initialize/shutdown/exit, full-document synchronization and versioned
publishDiagnostics for HOL/IHOL sources and DTT sources. If a root contains
`henpeck.json`, open buffers overlay that project's ordered dependencies;
checking detects errors in the actual native parser/elaborator/prover.
Otherwise a document is checked in isolation. Byte columns are converted into
UTF-16 editor positions. Outdated or duplicate document revisions cannot
replace newer results. Closing the document clears diagnostics. The process
does not load untrusted project-native plugins, and source/response sizes
and checker wall time are bounded (the trusted executable is not sandboxed).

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

Full synchronization and synchronous checking are intentional. Versioned
diagnostics are supported; completion, semantic tokens, goto-definition,
incremental text diffs and multi-root workspace folders are not advertised.
