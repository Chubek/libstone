# Demiurge standard library

Import modules by their case-sensitive names, as in `import Tables Vectors`.
Follow a module link for operand types, argument order and implementation.
In the new modules each `# example` holds a JSON pair of arguments and
expected result. The test suite runs these through a generated IR machine.

## Example

```
program FirstColumn
use Filter
import Tables JsonLines Data
let input stdin
let table csvRead input
let columns transposeTable table
let first jsonAt columns 0
let result pretty first
emit result
```

This reads CSV from standard input and prints its first column as JSON.
Each row must have the same number of columns. An empty table has no first column.

## Text and presentation

| Module | Purpose | Operators |
| --- | --- | --- |
| [Text](Text.dlib) | Strings, words and separators. | `upper`, `lower`, `trim`, `concat`, `replace`, `split`, `words`, `lines`, `join`, `length`, `contains`, `starts` |
| [Case](Case.dlib) | Unicode-aware case transforms and comparisons. | `caseFold`, `caseTitle`, `caseSwap`, `caseCap`, `caseEqual` |
| [Unicode](Unicode.dlib) | Normalize and inspect Unicode code points. | `unicodeNFC`, `unicodeNFD`, `unicodeNFKC`, `codePoints`, `fromPoints`, `unicodeCategories` |
| [Layout](Layout.dlib) | Widths count characters, not terminal cells. | `wrapText`, `padLeft`, `padRight`, `centerText`, `dedentText` |
| [Regex](Regex.dlib) | Input precedes pattern. Matches return the entire match. | `regexAll`, `regexFull`, `regexHas`, `regexSub`, `regexEscape` |
| [Diff](Diff.dlib) | Compare lists of lines without trailing line terminators. | `diffLines`, `diffOld`, `diffNew`, `diffUnified`, `closeNames` |
| [Html](Html.dlib) | Escape plain text for HTML elements and quoted attributes. | `htmlEscape`, `htmlText`, `htmlUnescape`, `htmlList`, `htmlPre` |

## Collections and search

| Module | Purpose | Operators |
| --- | --- | --- |
| [Lists](Lists.dlib) | Line processing and numeric conversions. | `sort`, `reverse`, `uniq`, `count`, `head`, `tail`, `grep`, `prefix`, `numbers`, `strings`, `order` |
| [Sequence](Sequence.dlib) | Zero-based indexing and half-open slices. | `lineAt`, `lineSlice`, `appendLine`, `concatLines`, `enumerateLines` |
| [Sets](Sets.dlib) | Set results are sorted and duplicate-free. | `setUnion`, `setIntersection`, `setDifference`, `setXor`, `isSubset` |
| [Search](Search.dlib) | Insertion positions assume ascending integers. | `lowerBound`, `upperBound`, `findLine`, `findAll`, `hasLine` |
| [Frequency](Frequency.dlib) | Ties follow first occurrence. | `histogram`, `topNames`, `duplicates`, `singletons`, `occurrences` |
| [Patterns](Patterns.dlib) | Case-sensitive wildcard matching over strings, including slashes. | `wildMatch`, `wildKeep`, `wildDrop`, `wildAny`, `wildCount` |
| [Predicates](Predicates.dlib) | Tests on integers and strings. | `even`, `odd`, `positive`, `negative`, `nonempty`, `digit`, `alpha`, `blank` |

## Arithmetic and logic

| Module | Purpose | Operators |
| --- | --- | --- |
| [Math](Math.dlib) | Integer arithmetic, ranges and conversions. | `add`, `sub`, `mul`, `div`, `mod`, `abs`, `min`, `max`, `range`, `sum`, `product`, `decimal`, `integer` |
| [Logic](Logic.dlib) | Boolean expressions, comparison and selection. | `and`, `or`, `not`, `lt`, `eq`, `match`, `choose`, `select` |
| [Stats](Stats.dlib) | Reductions and descriptive statistics. Imports Math. | `sizeOf`, `minimum`, `maximum`, `meanFloor`, `medianLow`, `cumulative`, `ascending`, `square` |
| [Vectors](Vectors.dlib) | Pairwise operations require equal lengths. | `vectorAdd`, `vectorSub`, `dotProduct`, `scaleVector`, `normSquared` |
| [Integers](Integers.dlib) | Exact integer arithmetic with floor and ceiling division. | `ceilDiv`, `intRoot`, `intPower`, `signum`, `quotRem` |
| [Bits](Bits.dlib) | Signed integer operations. Population count uses the magnitude. | `bitAnd`, `bitOr`, `bitXor`, `bitCount`, `shiftLeft`, `shiftRight` |
| [Radix](Radix.dlib) | Format integers without prefixes or parse with an explicit base. | `binaryText`, `octalText`, `hexText`, `parseBase`, `decimalWidth` |
| [Combinatorics](Combinatorics.dlib) | Exact counting, including empty selections. | `factorial`, `combinations`, `permutations`, `pascalRow`, `multinomial` |
| [NumberTheory](NumberTheory.dlib) | Divisibility and common factors. | `gcd`, `lcm`, `coprime`, `divisible`, `commonFactor` |

## Dates and times

| Module | Purpose | Operators |
| --- | --- | --- |
| [Date](Date.dlib) | ISO calendar dates, measured in whole days. | `dateAdd`, `daysBetween`, `isoWeekday`, `dateParts`, `dateOrdinal` |
| [Calendar](Calendar.dlib) | Gregorian calendar queries with ISO weekday numbering. | `leapYear`, `monthDays`, `firstWeekday`, `yearDays`, `isoWeek` |
| [Clock](Clock.dlib) | UTC timestamps in whole Unix seconds. | `epochISO`, `epochDate`, `epochTime`, `epochDay`, `daySecond` |
| [Duration](Duration.dlib) | Whole seconds. Parts use floor division with a nonnegative remainder. | `fromMinutes`, `fromHours`, `fromDays`, `durationParts`, `durationText` |

## Files and command lines

| Module | Purpose | Operators |
| --- | --- | --- |
| [Files](Files.dlib) | Filesystem reads and environment lookup. Requires Unix. | `read`, `basename`, `parent`, `path`, `exists`, `size`, `entries`, `glob`, `cwd`, `env` |
| [Streams](Streams.dlib) | Read standard input. Requires Unix. | `stdin`, `readlines` |
| [UnixPaths](UnixPaths.dlib) | Lexical POSIX paths without filesystem access. | `pathNormalize`, `pathSuffix`, `pathStem`, `pathParts`, `pathRelative`, `pathAbsolute` |
| [Shell](Shell.dlib) | POSIX argument quoting and tokenization only. No commands run. | `shellSplit`, `shellJoin`, `shellQuote`, `shellTokens`, `shellNormalize` |

## Structured data and encodings

| Module | Purpose | Operators |
| --- | --- | --- |
| [Data](Data.dlib) | JSON access, formatting and CSV columns. | `parse`, `get`, `keys`, `pretty`, `encode`, `csv` |
| [Objects](Objects.dlib) | JSON object operations return new objects. Right keys override left keys. | `objectHas`, `objectMerge`, `objectDrop`, `objectSelect`, `objectSize` |
| [Tables](Tables.dlib) | Delimited rows with CSV quoting and strict rectangular transposition. | `csvRead`, `tsvRead`, `csvWrite`, `tsvWrite`, `transposeTable` |
| [JsonLines](JsonLines.dlib) | One JSON value per nonblank line, with arrays for batches. | `jsonLines`, `jsonRecords`, `jsonAt`, `jsonCount`, `jsonColumn` |
| [Bytes](Bytes.dlib) | Byte vectors contain integers in the range 0 through 255. | `utf8Encode`, `utf8Decode`, `hexEncode`, `hexDecode`, `byteLength` |
| [Base64](Base64.dlib) | Standard Base64 with strict decoding, byte vectors or UTF-8 text. | `base64Encode`, `base64Decode`, `base64Bytes`, `base64Values`, `base64Url` |
| [Url](Url.dlib) | URL decomposition and relative resolution without network access. | `urlScheme`, `urlHost`, `urlPath`, `urlQuery`, `urlJoin` |
| [Query](Query.dlib) | Query strings preserve blank and repeated values. | `queryParse`, `queryBuild`, `queryValues`, `quoteComponent`, `unquoteComponent` |
