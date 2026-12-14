## Understanding Grammar Notations Used in PLT Textbooks *('Cheatsheet')*
### Chubak Bidpaa (Based on the 3rd edition of TDB, pages 198-199)

PLT textboks often use Greek and Latin letters to denote grammatic notations such as terminal, non-terminals, and other such concepts.
For a beginner (like me!) it could be rather overwhelming. So I created this _cheatsheet_ to be used as reference for any curious person or learners, alike.

#### Categories

**Always Terminal**

T1. Lowercase letters early in the alphabet (`a`, `b`, `c`, ...)
T2. Operators and symbols (`+`, `*`, `/`...)
T3. Punctuation symbols ( `(`, `{`, `,`...)
T4. The digits (`0`..`9`)
T5. Boldface strings (**if**, **id**)

**Always Nonterminal**

NT1. Uppercase letters early in the alphabet (`A`, `B`, `C`, ...)
NT2. Start symbols is always an uppercase `S`
NT3. Lower, italic names, e.g. **expr** and **stmt**
NT4. Uppercase letters such as E, T, and F reckon back to constructs (Expression, Term, Factor)


**Either Terminal, Nonterminal or Production**

TNT1. Uppercase letters late in the alphabet (`X`, `Y`, `Z`)
TNT2. Lowercase letters late in the alphabet denote _strings of terminals_ (`x`, `y`, `z`)
TNT3. Lowercase Greek letters denote (possibly empty) _strings of grammar symbols_ (`α`, `β`, `ζ`)
TNT4. `A -> ζ` (or any letter of TNT3) denotes a _production_
TNT5. Likewise, `A -> ζ₀ | ζ₁ | ζ₂ ...` denotes a _production with alternatives_

Good luck!
