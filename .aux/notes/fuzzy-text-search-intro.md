**Fuzzy text search** is a technique for finding items that approximately match a search query, even if the query isn't exact.

### Example:

Given this list:

```
application
apple
pineapple
append
banana
```

If you search for `apl` using fuzzy search, it may match:

* `apple` (contains 'a', then 'p', then 'l')
* `application`
* `pineapple`

The characters don't have to be adjacent—just appear in order.

### Key traits:

* Matches non-contiguous character sequences
* Ranks results by "closeness" to the query
* Tolerant of typos and omissions

Used in tools like `fzf`, `ripgrep`, IDEs, and search bars.
`fzf` uses a **custom scoring algorithm** optimized for speed and usability in interactive CLI environments.

### Key aspects of `fzf`'s fuzzy matching algorithm:

1. **Subsequence matching**:
   The query must be a **subsequence** of the candidate (characters appear in order, not necessarily adjacent).

2. **Scoring**:
   Candidates are scored based on:

   * Match **positions** (earlier is better)
   * **Compactness** of the match (consecutive characters are better)
   * **Consecutiveness** (runs of characters are weighted more)
   * **Start-of-word/filename** matches (e.g. after `/`, `_`, `-`, or camel case boundary)

3. **Ranking**:
   All matches are ranked in descending score order and displayed in real time.

### Not used:

* It does **not** use edit-distance (like Levenshtein)
* It does **not** use regular expressions (unless enabled with options)

### Implementation:

* Written in Go
* Highly optimized for performance (can handle thousands of lines in milliseconds)

If you're looking for edit-distance-based search (e.g. tolerant to transpositions, deletions), that's a different class—`fzf` focuses on fast subsequence-based fuzzy matching.
