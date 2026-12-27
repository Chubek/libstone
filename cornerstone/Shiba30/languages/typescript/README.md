# TypeScript profile

This profile uses the official TypeScript compiler API to parse one UTF-8
`.ts` file from standard input. It requires Node.js 18 or newer and the
`typescript` package, version 5.6 or newer. The profile uses normal Node package
lookup (including `NODE_PATH`), common global install directories, or an
installed package in the repository’s `.aux` tree. The official documentation
checkout at `.aux/sources-of-truth/typscript-material/TypeScript-Website-2`
does not itself provide the compiler; its installed `node_modules/typescript`
is usable if present. Use a trusted compiler installation.

With the process provider enabled:

```sh
printf 'const answer: number = 42;\n' |
  shiba-front --profile typescript --target ast -
printf 'const answer: number = "forty-two";\n' |
  shiba-front --profile typescript --analyze --semantic-status -
```

The parser exports the compiler's structural AST in postorder. Node kinds
use TypeScript's `SyntaxKind` names, leaf text uses the original spelling, and
ranges are half-open UTF-8 byte offsets from the start of stdin. The root
covers the entire input. Comments, whitespace and punctuation tokens omitted
from the compiler's structural AST are not reconstructed as a separate CST.
The parser reports the first compiler parse diagnostic; TypeScript defers
some grammar checks to its checker. This profile does not select JSX/TSX, JS,
or declaration-file mode based on the input filename.

Semantic checking is opt-in. The checker uses strict settings for a single
virtual `.ts` file and the compiler's bundled ES2022 types. Built-in `lib`
references can add further compiler libraries, such as `dom`. It does not
evaluate or emit the input, read its project configuration, run source-side
plugins, or load its files or packages. Unresolved modules, file or package
references, and `@ts-nocheck` make the check incomplete. So does
`no-default-lib` when it is honored by the installed compiler. An isolated
check reports the first TypeScript error, or `CHECKED` if it finds none. Use
`--require-checked` when an incomplete result must fail the command. The normal
Shiba30 process-provider size, node, depth and timeout limits apply.

To run the standalone provider tests with the compiler installed:

```sh
node --test cornerstone/Shiba30/languages/typescript/test.cjs
```
