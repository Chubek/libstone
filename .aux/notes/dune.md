Dune is OCaml's primary build system and package manager, designed to be fast, composable, and easy to use. It handles compilation, linking, testing, documentation generation, and package management for OCaml projects.

## Installation and Basic Setup

Dune is typically installed via opam:
```bash
opam install dune
```

For a new project, initialize with:
```bash
dune init project myproject
cd myproject
```

This creates a basic project structure with a `dune-project` file at the root.

## Project Structure

A typical dune project has this structure:
```
myproject/
├── dune-project          # Project metadata
├── lib/
│   ├── dune             # Library build configuration
│   └── mylib.ml
├── bin/
│   ├── dune             # Executable build configuration
│   └── main.ml
└── test/
    ├── dune
    └── test_mylib.ml
```

## Core Configuration Files

**dune-project**: The root configuration file specifying project metadata, dependencies, and global settings:
```lisp
(lang dune 3.0)
(name myproject)
(version 0.1.0)

(package
 (name myproject)
 (depends ocaml dune base stdio))

(formatting
 (enabled_for ocaml reason))
```

**dune files**: Directory-level build specifications using s-expression syntax. Each directory can have its own `dune` file defining how to build contents of that directory.

## Building Libraries

A library `dune` file example:
```lisp
(library
 (public_name myproject.core)
 (name core)
 (libraries base stdio lwt)
 (preprocess (pps ppx_deriving.show)))
```

Key library options:
- `public_name`: How other packages reference this library
- `name`: Internal name for this project
- `libraries`: Dependencies
- `preprocess`: Preprocessors like ppx extensions
- `modules`: Specify which modules to include/exclude
- `wrapped`: Whether to wrap modules in a namespace

## Building Executables

An executable `dune` file:
```lisp
(executable
 (public_name myapp)
 (name main)
 (libraries myproject.core cmdliner))
```

For multiple executables:
```lisp
(executables
 (public_names app1 app2)
 (names main1 main2)
 (libraries shared_lib))
```

## Testing

Dune supports several testing approaches:

**Inline tests** using libraries like `alcotest`:
```lisp
(library
 (name mylib)
 (inline_tests)
 (preprocess (pps ppx_inline_test)))
```

**Test executables**:
```lisp
(test
 (name test_suite)
 (libraries mylib alcotest))
```

**Expect tests** for output verification:
```lisp
(executable
 (name example)
 (modules example))

(rule
 (target example.output)
 (deps ./example.exe)
 (action (run ./example.exe > example.output)))
```

## Rules and Actions

Dune's rule system allows custom build actions. Rules define how to generate targets from dependencies:

```lisp
(rule
 (target generated.ml)
 (deps input.txt generator.exe)
 (action (run ./generator.exe %{deps} -o %{target})))
```

**Common actions**:
- `(run <command> <args>)`: Execute a command
- `(copy <src> <dst>)`: Copy files
- `(write-file <file> <content>)`: Create files with content
- `(bash <command>)`: Run bash commands
- `(system <command>)`: Run system commands

**Variables** in actions:
- `%{target}`: The rule's target
- `%{deps}`: All dependencies
- `%{bin:program}`: Path to an executable
- `%{lib:library:file}`: Path to library files

## Advanced Features

**Aliases** group related targets:
```lisp
(alias
 (name runtest)
 (deps test1.exe test2.exe)
 (action (progn
          (run ./test1.exe)
          (run ./test2.exe))))
```

**Preprocessing** with ppx:
```lisp
(library
 (preprocess (pps ppx_jane ppx_deriving.show)))
```

**Foreign libraries** for C bindings:
```lisp
(library
 (name mylib)
 (c_library_flags -lssl -lcrypto)
 (foreign_stubs
  (language c)
  (names stub1 stub2)))
```

**OCaml version constraints**:
```lisp
(library
 (name compat)
 (enabled_if (>= %{ocaml_version} 4.08)))
```

## Common Commands

**Building**:
```bash
dune build                    # Build all targets
dune build @install          # Build installable artifacts
dune build bin/myapp.exe     # Build specific target
```

**Testing**:
```bash
dune runtest                 # Run all tests
dune runtest --watch         # Watch mode
dune promote                 # Accept expect test changes
```

**Execution**:
```bash
dune exec ./bin/myapp.exe    # Run executable
dune exec -- myapp --help   # Run with arguments
```

**Development**:
```bash
dune utop                    # Start utop with project loaded
dune clean                   # Clean build artifacts
dune fmt                     # Format code (if configured)
```

## Workspace Configuration

For multi-package projects, use `dune-workspace`:
```lisp
(lang dune 3.0)

(context default)

(context
 (default
  (name cross)
  (toolchain windows)))
```

This allows building for multiple targets or with different compiler configurations.

## Installation and Packaging

Dune integrates with opam for package management. The `dune-project` file can generate `.opam` files automatically:

```lisp
(package
 (name myproject)
 (synopsis "A short description")
 (description "A longer description")
 (depends
  (ocaml (>= 4.08))
  (dune (>= 3.0))
  base
  stdio)
 (tags (topics web http)))
```

Generate opam files with:
```bash
dune build @install
```

Dune's strength lies in its simplicity, speed, and comprehensive feature set that covers the entire OCaml development workflow from compilation to testing to packaging.
