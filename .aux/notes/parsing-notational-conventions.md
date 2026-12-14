# These symbols are...

## Terminals:
+ Lowercase letters, early in alphabet
+ Operator symbols, e.g. + and *
+ Punctuation and brackets
+ Digits (not numbers, digits)
+ Boldface strings

## Non-terminals
+ Uppercase letters, early in alphabet
+ The letter S meaning 'Start Symbol'
+ Lowercase, italicized names e.g. _expr_
+ When discussing constructs, uppercase letters may be used, e.g. E (expression), T (term), F (factor), KW (keyword)...
+ Uppercase letters late in the alphabet, represent _grammar symbols_ (e.g. either a terminal or a non-terminal)
+ Lowercase letters late in the alphabet, represent (possibly empty) strings of terminals
+ Lowercase Greek letters represent (possibly empty) strings of grammar symbols, so, `A -> \alpha` represents a generic production where non-terminal (aka the 'head', LHS) is `A` and `\alpha` is the body (or RHS).
+ Common heads imply alternation (`|` in EBNF)
+
