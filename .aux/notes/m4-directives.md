# GNU `m4` Directives

| **Directive**         | **Signature**                              | **Description**                                                                                                                                             |
|------------------------|--------------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `define`              | `define(NAME, VALUE)`                      | Defines a macro named `NAME` with the replacement text `VALUE`. If `VALUE` is omitted, the macro expands to an empty string.                                |
| `undefine`            | `undefine(NAME)`                           | Removes the definition of a macro named `NAME`.                                                                                                             |
| `ifdef`               | `ifdef(NAME, IF-TRUE, IF-FALSE)`           | Tests whether `NAME` is defined. Expands to `IF-TRUE` if defined, otherwise `IF-FALSE`.                                                                      |
| `ifelse`              | `ifelse(ARG1, ARG2, IF-EQUAL, IF-NOT-EQUAL)`| Compares two arguments. Expands to `IF-EQUAL` if `ARG1` equals `ARG2`, otherwise `IF-NOT-EQUAL`.                                                            |
| `include`             | `include(FILENAME)`                        | Includes the contents of the file `FILENAME`. If the file is not found, an error is raised.                                                                 |
| `sinclude`            | `sinclude(FILENAME)`                       | Silently includes the contents of `FILENAME`. If the file is not found, no error is raised.                                                                 |
| `dnl`                 | `dnl`                                      | Discards everything on the current line after the `dnl` directive. Useful for comments.                                                                     |
| `divert`              | `divert(NUMBER)`                           | Diverts output to a specified number stream. Default is `0`.                                                                                                |
| `undivert`            | `undivert(NUMBER)`                         | Outputs the contents of the specified diversion. If no `NUMBER` is specified, outputs all diversions in order.                                              |
| `divnum`              | `divnum()`                                 | Expands to the current diversion number.                                                                                                                    |
| `dumpdef`             | `dumpdef([NAME...])`                       | Displays the current definitions of one or more macros. If no `NAME` is provided, all macro definitions are displayed.                                       |
| `traceon`             | `traceon([NAME...])`                       | Enables tracing for specified macros. If no `NAME` is provided, enables tracing for all macros.                                                             |
| `traceoff`            | `traceoff([NAME...])`                      | Disables tracing for specified macros. If no `NAME` is provided, disables tracing for all macros.                                                           |
| `pushdef`             | `pushdef(NAME, VALUE)`                     | Pushes a new definition for a macro `NAME`, preserving its previous definition.                                                                             |
| `popdef`              | `popdef(NAME...)`                          | Pops the most recent definition of one or more macros.                                                                                                      |
| `builtin`             | `builtin(NAME, ARG...)`                    | Invokes a built-in macro by `NAME` with the given arguments.                                                                                                |
| `m4exit`              | `m4exit([STATUS])`                         | Exits the `m4` process, optionally with the provided exit `STATUS`.                                                                                         |
| `m4wrap`              | `m4wrap(TEXT)`                             | Registers a string `TEXT` to be expanded at the end of the input stream.                                                                                    |
| `syscmd`              | `syscmd(COMMAND)`                          | Executes a shell `COMMAND` and discards its output.                                                                                                         |
| `esyscmd`             | `esyscmd(COMMAND)`                         | Executes a shell `COMMAND` and inserts its output into the input stream.                                                                                    |
| `sysval`              | `sysval()`                                 | Expands to the exit status of the last `syscmd` or `esyscmd` command.                                                                                       |
| `maketemp`            | `maketemp(TEMPLATE)`                       | Creates a temporary file name based on the `TEMPLATE`. The `TEMPLATE` must end with `XXXXXX`.                                                               |
| `errprint`            | `errprint(TEXT)`                           | Prints the `TEXT` to the standard error stream.                                                                                                             |
| `m4errprint`          | `m4errprint(TEXT)`                         | Similar to `errprint`, but specific to GNU `m4`.                                                                                                            |
| `incr`                | `incr(NUMBER)`                             | Increments the `NUMBER` by 1.                                                                                                                               |
| `decr`                | `decr(NUMBER)`                             | Decrements the `NUMBER` by 1.                                                                                                                               |
| `eval`                | `eval(EXPR)`                               | Evaluates the arithmetic expression `EXPR` and expands to its result.                                                                                       |
| `len`                 | `len(STRING)`                              | Expands to the length of the `STRING`.                                                                                                                      |
| `substr`              | `substr(STRING, START, LENGTH)`            | Extracts a substring from `STRING`, starting at `START` and up to `LENGTH` characters.                                                                       |
| `index`               | `index(STRING, SUBSTRING)`                 | Expands to the index of the first occurrence of `SUBSTRING` in `STRING`. Returns `-1` if not found.                                                         |
| `regexp`              | `regexp(STRING, REGEXP, REPLACEMENT)`      | Matches `STRING` against a regular expression `REGEXP` and optionally replaces matches with `REPLACEMENT`.                                                  |
| `format`              | `format(FORMAT, ARG...)`                   | Formats arguments according to a `printf`-style `FORMAT` string.                                                                                            |
| `translit`            | `translit(STRING, FROM, TO)`               | Transliterates characters in `STRING` from the `FROM` set to the `TO` set.                                                                                  |
| `defn`                | `defn(NAME...)`                            | Expands to the quoted definition of one or more macros.                                                                                                     |
| `shift`               | `shift(ARG1, ARG2, ...)`                   | Removes the first argument and returns the rest.                                                                                                            |
| `changequote`         | `changequote(START, END)`                  | Changes the quote characters used by `m4` to `START` and `END`.                                                                                             |
| `changeword`          | `changeword(REGEXP)`                       | Changes the syntax for macro names to match a regular expression `REGEXP`.                                                                                  |
| `debugmode`           | `debugmode(LEVEL)`                         | Sets the debugging level to `LEVEL`. Higher levels provide more debugging information.                                                                       |
| `__file__`            | `__file__()`                               | Expands to the current input file name.                                                                                                                     |
| `__line__`            | `__line__()`                               | Expands to the current input line number.                                                                                                                   |
| `__program__`         | `__program__()`                            | Expands to the name of the `m4` program.                                                                                                                    |

## Notes:
- **Quoted Arguments**: Many macros require arguments to be quoted to prevent premature expansion (e.g., `define(\`NAME\`, \`VALUE\`)`).
- **Diversions**: Output can be sent to numbered streams using `divert` and later retrieved with `undivert`.
- **Tracing**: Use `traceon` and `traceoff` for debugging macro expansions.
- **File Inclusion**: `include` and `sinclude` allow modularity by including external files.
- **Arithmetic Support**: `eval`, `incr`, and `decr` enable arithmetic operations.
- **String Manipulation**: `len`, `substr`, `index`, `regexp`, and `translit` provide robust string-processing capabilities.

This table provides an overview of all the built-in directives in GNU `m4`, along with their syntax and purpose.
