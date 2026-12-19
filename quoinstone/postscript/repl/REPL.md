# PostScript workbench

Build `quoin-ps-repl` with `-DPOSTSCRIPT_BUILD_REPL=ON`. Use a UTF-8 terminal;
the page proof is displayed in true color. On a narrow terminal the proof moves
under the output pane. The executable starts with one session named `main`.

| Key | Action |
| --- | --- |
| Enter | Submit the buffer, or add a line when delimiters remain open |
| Shift-Enter / Ctrl-Enter | Insert a line / submit immediately, on terminals that report modified Enter |
| Tab | Complete the word at the caret or the directive name after `{!` |
| Left / Right, Home / End | Move by grapheme or to either end of the draft |
| Up / Down | Recall this tab's submissions |
| F2 / F3 | Select the previous / next tab |
| Page Up / Page Down | Scroll through this tab's output |
| Ctrl-C / Ctrl-L | Clear the current draft / output |
| Ctrl-D | Delete at the caret, or quit when the draft is empty |
| Ctrl-Q | Quit |

Bracketed paste inserts text into the draft without submitting. The editor
colors PostScript numbers, executable and literal names, strings, comments,
and delimiters. Paired delimiters light up around the caret. Open procedures,
array and dictionary delimiters, and unfinished strings continue across lines.
History, drafts, interpreter state, output, and previews are independent per tab.

Redirect standard input or output for a plain transcript:

```sh
quoin-ps-repl <<'EOF'
/square {
  dup mul
} def
5 square
{!tab:"proof"}
showpage
{!switch:"main"}
2 mul
EOF
```

Batch mode uses the same multiline rules and directives. Each submission
reports its pages and any preview errors, then guest stdout, then its final
stack result or interpreter error. Both runners display
stdout as text, expanding tabs and escaping terminal controls and invalid
UTF-8 bytes. Long stdout entries are truncated in the transcript. Batch mode
returns 1 after any evaluation, directive, or preview error, or 2 on stream
failure.

## REPL directives

A submission whose first non-whitespace bytes are `{!` is a REPL command.
Submit a single directive with no trailing text, using one of these forms:

```text
{!name}
{!name:"string"}
{!name:(identifier)}
```

The string uses CCAMR string literal quoting and escaping. Tab names must be
unique, 1–64 UTF-8 bytes, without control characters or leading/trailing
PostScript whitespace. The workspace holds up to 32 tabs; drafts are limited
to 64 KiB. CCAMR parses the directive and its payload; the REPL validates the
command signature and dispatches a typed host action. Neither the directive nor
any PostScript submission is evaluated as Lua.

| Directive | Action |
| --- | --- |
| `{!help}` | List directives |
| `{!tab:"proof"}` | Open and select a new session |
| `{!switch:"main"}` | Select a named session |
| `{!rename:"job 1"}` | Rename the selected session |
| `{!close}` | Close the selected tab; at least one must remain |
| `{!clear}` | Clear the selected tab's output transcript |
| `{!reset}` | Reset its interpreter and page proof |
| `{!preview:(off)}` / `{!preview:(on)}` | Hide / show the tab's page proof |
| `{!quit}` | Exit |

## Embedding the workspace

Link `Quoinstone::PostscriptRepl` and include `<postscript/repl.hpp>` to use
`ReplWorkspace` from a UI of your own. The workspace starts in `main`; opening
a tab selects it and creates a fresh session. The typed tab methods return
`ReplTabStatus` and do not write to the transcript.

```cpp
using namespace quoinstone::postscript;

ReplWorkspace workspace;
if (workspace.open_tab("proof") == ReplTabStatus::ok) {
    const auto result = workspace.submit_with_result("(proof\\n) print 2 3 add showpage");
    // On evaluation, result->stdout_bytes contains the raw guest output.
    const auto messages = workspace.transcript();
    const auto page_count = workspace.preview().page_count;
    // Display the messages and page count in the host UI.
}
```

Submit complete inputs, including any of the directives above. Read
`tab_names()` and `active_tab()` after a submission that may change the tabs.
`submit_with_result()` returns the evaluation result if the session evaluated
the submission. Its `stdout_bytes` preserves the guest output byte for byte,
including any output before a PostScript error. `transcript()` returns a copy
from the active tab. The raster and error text in `preview()` borrow storage;
consume them before submitting again, closing the tab, or destroying the
workspace.

## Supplying a rasterizer

With the CMake package `QuoinstonePostscript`, link `Quoinstone::PostscriptRepl`
to embed the terminal or batch runner. Implement `Rasterizer::rasterize` in
your host and return a tightly packed RGBA8 `RasterPage` (top row first, straight
alpha):

```cpp
#include <postscript/repl.hpp>

int workbench(quoinstone::postscript::Rasterizer& renderer) {
    quoinstone::postscript::ReplOptions options;
    options.rasterizer = &renderer;
    return quoinstone::postscript::run_repl(options);
}
```

The runner calls the rasterizer synchronously whenever a session emits a
`RecordedPage`. The proof pane displays that tab's latest returned image as
colored half blocks and composites transparency over a paper background. A
missing rasterizer leaves the pane in recording-only mode. Invalid rasters and
rasterizer exceptions derived from `std::exception` are reported in the
transcript for each affected page, even if a later page renders successfully.
A caller's `SessionOptions::output` still receives each page record. Keep the
rasterizer, operator registry, and output sink alive for the duration of the runner.
Registered operator module names are included in highlighting and completion.

To preview pages in your own UI, use `ReplPreview` as `SessionOptions::output`
and read `raster()`, `page_count()`, or `error()` after each evaluation. For
multi-page submissions, pass a `ReplPreview::PageObserver` as the third
constructor argument to receive each update synchronously, including failures.
The observer receives the updated preview and must not reenter it or the
session. This adapter is available with `Quoinstone::Postscript` alone and
does not depend on TTyPack. Call `clear()` when resetting your UI's page preview.
