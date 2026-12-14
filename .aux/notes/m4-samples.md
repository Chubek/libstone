# Using GNU `m4` for Compile-Time Preprocessing in C Programs

## 1. Basic Macro Definition
Define a macro that substitutes a value in the code.

```m4
define(`VERSION', `1.0.0')
```

### Example:
Input:
```c
printf("Software version: VERSION\n");
```

After `m4` preprocessing:
```c
printf("Software version: 1.0.0\n");
```

---

## 2. Conditional Compilation
Use `ifdef` and `ifelse` to include or exclude code based on compile-time configuration.

### Example:
```m4
ifdef(`DEBUG', `
    printf("Debugging mode is enabled.\n");
', `
    printf("Debugging mode is disabled.\n");
')
```

Preprocessing with `DEBUG` defined:
```bash
m4 -DDEBUG input.c > output.c
```

Output:
```c
printf("Debugging mode is enabled.\n");
```

Preprocessing without `DEBUG`:
```bash
m4 input.c > output.c
```

Output:
```c
printf("Debugging mode is disabled.\n");
```

---

## 3. File Inclusion
Use `include` to pull in external configuration files or headers.

### Example:
`config.m4`:
```m4
define(`MAX_BUFFER_SIZE', `1024')
```

Input:
```c
#include <stdio.h>
include(`config.m4')
int buffer[MAX_BUFFER_SIZE];
```

After `m4` preprocessing:
```c
#include <stdio.h>
int buffer[1024];
```

---

## 4. Generating Code with Loops
Use `forloop` to generate repetitive code.

### Example:
```m4
forloop(`i', 1, 5, `
    printf("Iteration: i\n");
')
```

After `m4` preprocessing:
```c
printf("Iteration: 1\n");
printf("Iteration: 2\n");
printf("Iteration: 3\n");
printf("Iteration: 4\n");
printf("Iteration: 5\n");
```

---

## 5. Function-like Macros
Define macros with arguments for reusable code snippets.

### Example:
```m4
define(`SQUARE', `($1 * $1)')
```

Input:
```c
int x = SQUARE(5);
```

After `m4` preprocessing:
```c
int x = (5 * 5);
```

---

## 6. Managing Compile-Time Flags
Use macros to define compile-time flags.

### Example:
```m4
ifdef(`ENABLE_FEATURE_X', `
    printf("Feature X is enabled.\n");
')
```

Preprocessing with `ENABLE_FEATURE_X`:
```bash
m4 -DENABLE_FEATURE_X input.c > output.c
```

Output:
```c
printf("Feature X is enabled.\n");
```

---

## 7. Code Diversions for Output Control
Separate code fragments into different output streams.

### Example:
```m4
divert(1)
printf("This will go to diversion 1.\n");

divert(2)
printf("This will go to diversion 2.\n");

divert(0)
```

After `m4` preprocessing:
```c
printf("This will go to diversion 1.\n");
printf("This will go to diversion 2.\n");
```

---

## 8. String Manipulation
Use `translit` and `substr` for compile-time string manipulation.

### Example:
```m4
define(`ORIGINAL', `HelloWorld')
define(`LOWERCASE', `translit(ORIGINAL, `ABCDEFGHIJKLMNOPQRSTUVWXYZ', `abcdefghijklmnopqrstuvwxyz')')
printf("Lowercase: LOWERCASE\n");
```

After `m4` preprocessing:
```c
printf("Lowercase: helloworld\n");
```

---

## 9. Compile-Time Templating
Generate C functions dynamically using `m4`.

### Example:
```m4
define(`CREATE_FUNCTION', `
int $1($2) {
    return $3;
}
')

CREATE_FUNCTION(`add', `int a, int b', `a + b')
CREATE_FUNCTION(`subtract', `int a, int b', `a - b')
```

After `m4` preprocessing:
```c
int add(int a, int b) {
    return a + b;
}

int subtract(int a, int b) {
    return a - b;
}
```

---

## 10. Debugging with `traceon` and `traceoff`
Enable tracing to debug macro expansions.

### Example:
```m4
traceon(`MY_MACRO')
define(`MY_MACRO', `Hello, $1!')
MY_MACRO(`World')
traceoff(`MY_MACRO')
```

Preprocessing output:
```
m4trace: -1- MY_MACRO -> `Hello, World!'
```

---

## 11. Error Handling with `errprint`
Use `errprint` for compile-time error messages.

### Example:
```m4
ifdef(`ENABLE_X', `', `errprint("Warning: ENABLE_X is not defined.\n")')
```

Output during preprocessing:
```
Warning: ENABLE_X is not defined.
```

---

## 12. Auto-Generating Header Guards
Automatically add header guards to include files.

### Example:
```m4
define(`HEADER_GUARD', `MY_HEADER_FILE')
define(`INCLUDE_FILE', `
#ifndef HEADER_GUARD
#define HEADER_GUARD

// File contents go here.

#endif // HEADER_GUARD
')

INCLUDE_FILE
```

After `m4` preprocessing:
```c
#ifndef MY_HEADER_FILE
#define MY_HEADER_FILE

// File contents go here.

#endif // MY_HEADER_FILE
```

---

## 13. Configuring Build Environments
Use `m4` to generate configuration headers for different environments.

### Example:
Input:
```m4
define(`OS', `LINUX')
ifdef(`OS', `
    #define OS_NAME "OS"
', `
    #define OS_NAME "UNKNOWN"
')
```

After `m4` preprocessing:
```c
#define OS_NAME "LINUX"
```

---

## 14. Using `m4` with Autotools
`m4` is often used in combination with `autoconf` to generate `config.h` files for C projects.

Example `configure.ac`:
```m4
AC_INIT([MyProject], [1.0])
AC_CONFIG_HEADERS([config.h])
AC_DEFINE([ENABLE_FEATURE], [1], [Enable feature X])
AC_OUTPUT
```

Generated `config.h`:
```c
#define ENABLE_FEATURE 1
```

---

These examples demonstrate how GNU `m4` can be used for a wide range of compile-time preprocessing tasks. It is especially powerful for generating repetitive or conditional code and managing configuration in C programs.
