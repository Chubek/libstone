# Adobe PLRM §8.1 coverage checklist

The scope is the third edition’s operator summary, printed pages 508–523,
in `.aux/sources-of-truth/postscript-reference.txt`
(`sha256:830436b97eebff44889c5ae6f794f6b2bde75a9af9dd34369fb4eb6566206ab5`).
The checklist has **363 category/name rows, 343 unique names**, and **28
additional error names** listed separately. It includes names bound to constants,
dictionaries, arrays, or built-in procedures in the PLRM. Repeated names such
as `copy` and `token` are listed in each applicable category; a name is counted
only once within a category, regardless of overload count. The Errors rows
check ordinary dictionary lookup and do not assess error signaling or handlers.

## Reproduce the inventory

From the repository root, against a fresh standalone build:

```sh
B=/tmp/opencode/postscript-plrm-core
cmake -S quoinstone/postscript -B "$B" -DPOSTSCRIPT_BUILD_REPL=OFF -DBUILD_TESTING=ON
cmake --build "$B" --target quoin-ps postscript_debug-output postscript_operator_sdk
python3 quoinstone/postscript/tools/plrm-coverage.py "$B/postscript_debug-output" \
  > /tmp/opencode/postscript-plrm-coverage.tsv
ctest --test-dir "$B" --output-on-failure -R 'postscript\.(debug-output|debug_output_driver|operator_sdk)$'
```

`tools/plrm-coverage.py` transcribes the summary in printed order and emits a
row per category and name. The columns keep these independent checks:

| Column | Evidence |
|---|---|
| Guide page / stamp | Local guide slug and exact first-line digest match from `tools/audit.py`. `missing` means the guide exists but its expected module does not; `no-page` means there is no corresponding guide page. |
| Source module | `PSCommand` spelling in `Commands/*.lua`, independent of file name (`[` uses `lbracket.lua`, for example). |
| SDK catalog | `builtin_operator_catalog()` in the built SDK. |
| Fresh VM binding | Guest `where` and `load type` on an initially empty `Session`; `absent` is a failed lookup. For example, `true` and `false` can appear in the catalog while their effective bindings are booleans. |
| Behavior evidence | Specific cases described below. `not assessed in this inventory` does not mean unimplemented or untested elsewhere in the tree. |

`Outside §8.1` rows preserve guide/module names outside the summary without
adding them to the PLRM denominator. To check for missing ordinary VM names:

```sh
awk -F '\t' '$1 != "" && $2 != "Errors" && $8 == "absent" {print $2 ": " $3}' \
  /tmp/opencode/postscript-plrm-coverage.tsv
```

A lookup cannot establish overload coverage or match to PLRM state, errors,
rendering, device effects, resource handling, or filter algorithms.

The provenance audit found **195 guide pages and 196 matching module stamps**:
one guide page supplies both `[` and `]`. The type, attribute and conversion
category already has `type`, `cvlit`, `cvx`, `xcheck`, `executeonly`, `noaccess`,
`readonly`, `rcheck`, and `wcheck`. The relational/Boolean/bitwise category is
also already registered. The four debugging-output names in the File category
were a distinct gap that could use the existing stdout service.

## Remaining names in the verified build

The standalone SDK reported **247 catalog entries** in §8.1. A fresh session
bound **252 of 343 names**: the five additional bindings were `systemdict`,
`userdict`, `null`, `StandardEncoding`, and `ISOLatin1Encoding`. `true` and
`false` appeared in the catalog and resolved to booleans. The following **91
names** did not resolve in this build; regenerate the TSV when registrations
change. For names that do resolve, the behavior column indicates whether this
inventory assessed them.

| Category | No fresh VM binding |
|---|---|
| Dictionary | `errordict`, `$error`, `globaldict`, `statusdict` |
| Control | `start` |
| Type, attribute, and conversion | `cvrs` |
| File | `read`, `readhexstring`, `writehexstring`, `readline`, `bytesavailable`, `resetfile`, `status`, `run`, `currentfile`, `deletefile`, `renamefile`, `filenameforall`, `setfileposition`, `fileposition` |
| Resource | `findcolorrendering` |
| Virtual memory | `gcheck`, `startjob`, `defineuserobject`, `execuserobject`, `undefineuserobject`, `UserObjects` |
| Miscellaneous | `version`, `realtime`, `usertime`, `languagelevel`, `product`, `revision`, `serialnumber`, `executive`, `echo`, `prompt` |
| Graphics state (device-independent) | `clipsave`, `cliprestore`, `initgraphics`, `setstrokeadjust`, `currentstrokeadjust`, `currentcolorspace`, `currentcolor` |
| Graphics state (device-dependent) | `currenthalftone`, `setscreen`, `currentscreen`, `setcolorscreen`, `currentcolorscreen`, `settransfer`, `currenttransfer`, `setcolortransfer`, `currentcolortransfer`, `currentblackgeneration`, `currentundercolorremoval`, `setcolorrendering`, `currentcolorrendering`, `setoverprint`, `currentoverprint` |
| Path construction | `reversepath`, `uappend`, `upath`, `ucache` |
| Painting | `erasepage`, `image`, `colorimage`, `imagemask` |
| Insideness testing | `infill`, `ineofill`, `inufill`, `inueofill`, `instroke`, `inustroke` |
| Form and pattern | `execform` |
| Glyph and font | `FontDirectory`, `GlobalFontDirectory` |
| Interpreter parameter | `setsystemparams`, `currentsystemparams`, `setuserparams`, `currentuserparams`, `setdevparams`, `currentdevparams`, `vmreclaim`, `setvmthreshold`, `vmstatus`, `cachestatus`, `setcachelimit`, `setcacheparams`, `currentcacheparams`, `setucacheparams`, `ucachestatus` |

## Debug output: verified cases

Adobe specifies `=` and `==` as built-in procedures (§8.2, p. 526); Quoinstone
exposes those two names as registered operator objects. `==` formatting is
deliberately implementation-dependent in the PLRM. The local guide has no
reference page for `=`, `==`, `stack`, or `pstack`; the module headers cite the
PLRM directly.

| Name | Stack effect and tested behavior |
|---|---|
| `=` | `any →`; emits CVS-style text plus newline. Covers real and boolean scalars, literal and executable names, literal operators, binary strings containing NUL and `0xff`, and placeholders for null and composites without a CVS representation. Underflow and unreadable string are errors; rejected stdout writes preserve the operand. |
| `==` | `any →`; prints syntax-oriented text plus newline. Covers literal/executable names, operators, escaped strings, nested arrays, executable packed arrays, booleans, null, marks, dictionaries, unreadable strings and cyclic arrays. Cycles and nesting beyond eight expanded array levels produce a type placeholder. Underflow and stdout quota errors preserve the operands. |
| `stack` | `any1 … anyn → any1 … anyn`; prints CVS-style lines top first, including on a full operand stack without scratch pushes. Empty stack emits no bytes. An unreadable string stops printing and leaves earlier output and the entire operand stack intact. |
| `pstack` | `any1 … anyn → any1 … anyn`; prints syntax-style lines top first. Identity and shared contents of composites, unchanged stack at capacity, empty stack, and a rejected guest write are covered. |

The C++ test exercises the public catalog and `Session`/`evaluate`, including
guest stdout separate from diagnostic stack text. The Python driver verifies
raw CLI output, final stack display, and error offsets. The CCAMR checker
executes all four modules with `Runtime/vm.lua` and a test stdout sink.
The existing scalar-state and name-packing checker suites exercise the shared
CVS formatter through `cvs`. A separate representative CLI transcript
matched Ghostscript 10.08.0 byte-for-byte for `=` scalar/name/operator and
placeholder output, `==` name/operator/mark/null/dictionary output, and stack
order for `stack` and `pstack`.
