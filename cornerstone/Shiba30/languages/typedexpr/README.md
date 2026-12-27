# TypedExpr: actual Aurocks + typed ASDL + Shiba30

The example accepts a decimal integer addition without whitespace. It uses
an Aurocks-generated parser to produce the wrapper-based `Expr.asdl` AST.
The model is ASDL's actual `std.typed_ast` plugin; the transformation uses
ASDL's actual `std.rewrite` and checks the replacement again. Both are loaded
from the same ASDL model script. The resulting AST of `1+2` contains a
`Number` expression with value 3, with its original source span (0,3).

From this directory in the source checkout:

```sh
perl ../../../Aurocks/scripts/aurocks.pl --no-strpool TypedExpr.g > typed-expr-parser.c
cc -std=c99 -D_POSIX_C_SOURCE=200809L typed-expr-parser.c -o typed-expr-parser
cp TypedExpr.yaml.example TypedExpr.yaml
# Update both ./asdl-run paths in TypedExpr.yaml to your built asdl-run,
# or create a local symlink to the executable:
ln -s /absolute/path/to/asdl-run ./asdl-run
printf '1+2' | /absolute/path/to/shiba-front --manifest TypedExpr.yaml
```

The example requires external parser/script permission and an external-parser
enabled Shiba30 build. The generated parser, native ASDL tool and standard
library must be trusted. No native code is generated from the expression;
only its typed and transformed frontend AST is emitted.
