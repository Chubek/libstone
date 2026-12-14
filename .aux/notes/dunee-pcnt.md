In Dune, the build system for OCaml, the percent-sign-prefixed symbols like `%{input}` are called **variables** or **syntactic extensions**. They are placeholders that Dune expands to concrete values (file paths, directories, commands, etc.) during the build process. They are primarily used within `action` fields of `rule`, `preprocess`, `run`, and other stanzas.

These variables provide a powerful and flexible way to define build actions without hardcoding paths or relying on external shell scripts. Dune manages the context for these variables, ensuring they resolve to the correct values based on the current build environment and the specific rule being executed.

### How they work:

When Dune encounters a variable like `%{foo}` in an action, it looks up the corresponding value in its internal context and substitutes it. This substitution happens before the action command is executed.

### Categories and Common Examples:

Dune variables can be broadly categorized based on the type of information they provide:

#### 1. File and Path Variables

These are the most common and are used to refer to input, output, and dependency files.

* **`%{input}`**:
    * **Meaning:** The input file for the current rule or preprocessor.
    * **Context:** Used primarily in `(action ...)` within `preprocess` stanzas, or in custom `rule` stanzas where Dune infers the input.
    * **Example:** `(action (run cppo %{input} -o %{output}))`
* **`%{output}`**:
    * **Meaning:** The output file for the current rule or preprocessor.
    * **Context:** Used in `(action ...)` within `preprocess` stanzas and custom `rule` stanzas.
    * **Example:** `(action (run cppo %{input} -o %{output}))`
* **`%{targets}`**:
    * **Meaning:** All target files of the current rule.
    * **Context:** Used in `(action ...)` within `rule` stanzas. Useful when a rule produces multiple outputs.
    * **Example:** `(action (run my_generator -o %{targets}))` (if `my_generator` takes multiple output paths)
* **`%{path:<file-or-dir>}`**:
    * **Meaning:** The absolute path to a file or directory. Dune will automatically track this as a dependency.
    * **Context:** Used when you need the full path to a specific file or executable. The path is relative to the `dune` file.
    * **Example:** `(action (run %{path:./my_executable.exe} arg1 arg2))`
* **`%{dir}`**:
    * **Meaning:** The absolute path to the directory containing the current `dune` file.
    * **Context:** Useful for referencing files relative to the current `dune` file's location.
    * **Example:** `(action (run compiler -o %{dir}/output.o %{input}))`
* **`%{exe:<name>}`**:
    * **Meaning:** The path to an executable built by Dune. Dune will resolve `name` to the correct executable in the build context.
    * **Context:** For running other executables defined within your Dune project.
    * **Example:** `(action (run %{exe:my_other_program}))`
* **`%{dep:<file>}`**:
    * **Meaning:** The path to a single dependency file.
    * **Context:** Useful when you need to pass a specific dependency's path as an argument to a command.
    * **Example:** `(action (run my_tool --config %{dep:config.txt} %{input}))`
* **`%{deps}`**:
    * **Meaning:** All dependency files listed in the `(deps ...)` field of a rule.
    * **Context:** When a command takes multiple dependency files as arguments.
    * **Example:** `(action (run my_compiler %{deps}))`

#### 2. Environment and Configuration Variables

These provide access to information about the build environment or Dune's configuration.

* **`%{hash:<file>}`**:
    * **Meaning:** The hash of the content of a file.
    * **Context:** Rarely used directly in actions, but Dune uses this internally for caching and dependency tracking.
* **`%{bin:<name>}`**:
    * **Meaning:** The path to an executable found in the `PATH` or installed by `opam`. Dune resolves this using its internal lookup.
    * **Context:** For running external tools that are not part of your Dune project but are expected to be available (e.g., `bash`, `sed`, `grep`, or `cppo` as seen earlier).
    * **Example:** `(action (run %{bin:cppo} %{input} -o %{output}))`
* **`%{context_name}`**:
    * **Meaning:** The name of the build context (e.g., `default`, `release`, `4.14.0`).
    * **Context:** Useful for context-specific actions or paths.
    * **Example:** `(action (run %{bin:cp} %{input} %{dir}/artifacts/%{context_name}))`
* **`%{build_dir}`**:
    * **Meaning:** The path to the root of the `_build` directory for the current context.
    * **Context:** For explicitly referencing files within the build directory.
* **`%{workspace_root}`**:
    * **Meaning:** The absolute path to the root of your Dune workspace (where the `dune-workspace` or `dune-project` file is).
    * **Context:** Useful for referencing files relative to the top of your project, regardless of the current `dune` file's location.

#### 3. Special Variables / Syntactic Extensions

These are not simple substitutions but provide more complex functionalities.

* **`%{read:<file>}`**:
    * **Meaning:** Reads the content of a file and substitutes it directly into the command line.
    * **Context:** Useful for passing dynamic content (e.g., a list of arguments, a script) from a file.
    * **Example:** `(action (run my_script_executor %{read:script_args.txt}))`
* **`%{corrected-suffix:<suffix>}`**:
    * **Meaning:** This is a more advanced variable used in specific scenarios (e.g., `diff` stanzas) to correctly handle suffixes. Less common for general use.
* **`%{ocaml_version}`**:
    * **Meaning:** The version of the OCaml compiler used in the current switch.
    * **Context:** Conditional compilation or actions based on OCaml version.
    * **Example:** `(enabled_if (>= %{ocaml_version} "5.0.0"))`

### How Dune handles them:

Dune builds a dependency graph. When it encounters a variable, it ensures that the file or directory referred to by the variable is available *before* the action that uses it is executed. If `%{path:foo.ml}` is used, Dune will ensure `foo.ml` is copied to the build directory (if it's a source file) or built (if it's a generated file) before the action runs.

Understanding these variables is key to writing effective and robust Dune build rules, especially when you need to define custom actions or integrate external tools.
