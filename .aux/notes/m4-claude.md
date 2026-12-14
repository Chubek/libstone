# GNU m4 Reference Guide with C Preprocessing Examples

## Core m4 Directives

### Text Processing Directives

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `define` | `define(name, [expansion])` | Defines a macro with optional expansion text |
| `undefine` | `undefine(name1, [name2, ...])` | Removes macro definitions |
| `defn` | `defn(name1, [name2, ...])` | Returns the definition of macros |
| `pushdef` | `pushdef(name, [expansion])` | Pushes a macro definition onto a stack |
| `popdef` | `popdef(name1, [name2, ...])` | Pops macro definitions from stack |

### Conditional Processing

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `ifdef` | `ifdef(name, string1, [string2])` | Tests if macro is defined |
| `ifelse` | `ifelse(str1, str2, equal, [not-equal])` | Compares strings and conditionally expands |
| `len` | `len(string)` | Returns length of string |
| `index` | `index(string, substring)` | Returns position of substring (-1 if not found) |
| `regexp` | `regexp(string, regexp, [replacement])` | Regular expression matching/substitution |

### String Manipulation

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `substr` | `substr(string, from, [length])` | Extracts substring |
| `translit` | `translit(string, chars, replacement)` | Transliterates characters |
| `patsubst` | `patsubst(string, regexp, [replacement])` | Pattern substitution |
| `format` | `format(format-string, [args])` | Printf-style formatting |

### Arithmetic Operations

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `incr` | `incr(number)` | Increments number by 1 |
| `decr` | `decr(number)` | Decrements number by 1 |
| `eval` | `eval(expression, [radix], [width])` | Evaluates arithmetic expression |

### File Operations

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `include` | `include(filename)` | Includes and processes file |
| `sinclude` | `sinclude(filename)` | Silent include (no error if file missing) |
| `divert` | `divert([number])` | Redirects output to numbered stream |
| `undivert` | `undivert([numbers])` | Outputs diverted text |

### System Integration

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `syscmd` | `syscmd(command)` | Executes system command |
| `sysval` | `sysval` | Returns exit status of last syscmd |
| `maketemp` | `maketemp(template)` | Creates temporary filename |
| `errprint` | `errprint(message)` | Prints to stderr |

### Quote and Comment Control

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `changequote` | `changequote([start], [end])` | Changes quote characters |
| `changecom` | `changecom([start], [end])` | Changes comment delimiters |
| `dnl` | `dnl` | Delete to next line (comment) |

### Advanced Features

| Directive | Signature | Description |
|-----------|-----------|-------------|
| `shift` | `shift([arg1], [arg2], ...)` | Shifts argument list left |
| `dumpdef` | `dumpdef([names])` | Dumps macro definitions to stderr |
| `traceon` | `traceon([names])` | Enables tracing for macros |
| `traceoff` | `traceoff([names])` | Disables tracing for macros |

## C Preprocessing Examples

### 1. Basic Configuration Management

**config.m4.h:**
```c
dnl Configuration template for C project
define(`PROJECT_NAME', `MyProject')dnl
define(`VERSION_MAJOR', `2')dnl
define(`VERSION_MINOR', `1')dnl
define(`VERSION_PATCH', `0')dnl
define(`DEBUG_MODE', `1')dnl

#ifndef CONFIG_H
#define CONFIG_H

#define PROJECT_NAME "PROJECT_NAME"
#define VERSION_STRING "VERSION_MAJOR.VERSION_MINOR.VERSION_PATCH"
#define VERSION_MAJOR VERSION_MAJOR
#define VERSION_MINOR VERSION_MINOR
#define VERSION_PATCH VERSION_PATCH

ifdef(`DEBUG_MODE', `
#define DEBUG 1
#define LOG_LEVEL 3
', `
#define DEBUG 0
#define LOG_LEVEL 1
')dnl

ifelse(DEBUG_MODE, `1', `
#define DBG_PRINT(fmt, ...) \
    fprintf(stderr, "[DEBUG] " fmt "\n", ##__VA_ARGS__)
', `
#define DBG_PRINT(fmt, ...) do {} while(0)
')dnl

#endif /* CONFIG_H */
```

### 2. Platform-Specific Code Generation

**platform.m4.c:**
```c
dnl Platform-specific implementation
define(`TARGET_OS', `LINUX')dnl
define(`ARCH', `X86_64')dnl

#include <stdio.h>
#include <stdlib.h>

ifelse(TARGET_OS, `LINUX', `
#include <unistd.h>
#include <sys/types.h>
#define PLATFORM_SLEEP(ms) usleep((ms) * 1000)
#define PLATFORM_GETPID() getpid()
', TARGET_OS, `WINDOWS', `
#include <windows.h>
#define PLATFORM_SLEEP(ms) Sleep(ms)
#define PLATFORM_GETPID() GetCurrentProcessId()
', `
#error "Unsupported platform"
')dnl

void platform_info(void) {
    printf("Platform: TARGET_OS\n");
    printf("Architecture: ARCH\n");
    printf("Process ID: %d\n", PLATFORM_GETPID());
}

ifelse(ARCH, `X86_64', `
void optimized_function(void) {
    /* 64-bit optimized version */
    printf("Using 64-bit optimizations\n");
}
', `
void optimized_function(void) {
    /* Generic version */
    printf("Using generic implementation\n");
}
')dnl
```

### 3. Feature Flag System

**features.m4.h:**
```c
dnl Feature configuration system
define(`ENABLE_LOGGING', `1')dnl
define(`ENABLE_NETWORKING', `1')dnl
define(`ENABLE_DATABASE', `0')dnl
define(`ENABLE_ENCRYPTION', `1')dnl
define(`MAX_CONNECTIONS', `100')dnl

#ifndef FEATURES_H
#define FEATURES_H

/* Feature flags */
define(`FEATURE_FLAG', `
ifdef(`ENABLE_$1', `
ifelse(ENABLE_$1, `1', `#define FEATURE_$1 1', `#define FEATURE_$1 0')
', `#define FEATURE_$1 0')
')dnl

FEATURE_FLAG(`LOGGING')
FEATURE_FLAG(`NETWORKING')
FEATURE_FLAG(`DATABASE')
FEATURE_FLAG(`ENCRYPTION')

/* Configuration constants */
#define MAX_CONNECTIONS MAX_CONNECTIONS

/* Conditional compilation blocks */
ifdef(`ENABLE_LOGGING', `
ifelse(ENABLE_LOGGING, `1', `
#define LOG(level, msg, ...) \
    printf("[%s] " msg "\n", level, ##__VA_ARGS__)
', `
#define LOG(level, msg, ...) do {} while(0)
')
', `
#define LOG(level, msg, ...) do {} while(0)
')dnl

ifdef(`ENABLE_NETWORKING', `
ifelse(ENABLE_NETWORKING, `1', `
int network_init(void);
int network_send(const char* data, size_t len);
int network_recv(char* buffer, size_t max_len);
void network_cleanup(void);
')dnl
')dnl

#endif /* FEATURES_H */
```

### 4. Code Generation with Loops

**arrays.m4.c:**
```c
dnl Generate array processing functions
define(`ARRAY_SIZE', `10')dnl
define(`DATA_TYPES', `int, float, double, char')dnl

#include <stdio.h>
#include <string.h>

dnl Macro to generate array functions for each type
define(`GENERATE_ARRAY_FUNCS', `
void print_$1_array(const $1* arr, size_t size) {
    printf("$1 array: ");
    for (size_t i = 0; i < size; i++) {
        ifelse($1, `char', `
        printf("%c ", arr[i]);
        ', $1, `float', `
        printf("%.2f ", arr[i]);
        ', $1, `double', `
        printf("%.2lf ", arr[i]);
        ', `
        printf("%d ", arr[i]);
        ')dnl
    }
    printf("\n");
}

$1 sum_$1_array(const $1* arr, size_t size) {
    $1 sum = 0;
    for (size_t i = 0; i < size; i++) {
        sum += arr[i];
    }
    return sum;
}
')dnl

dnl Generate functions for each data type
define(`PROCESS_TYPES', `ifelse($#, 1, `GENERATE_ARRAY_FUNCS($1)', `GENERATE_ARRAY_FUNCS($1)
PROCESS_TYPES(shift($@))')')dnl

PROCESS_TYPES(DATA_TYPES)

/* Example usage */
int main(void) {
    int int_array[ARRAY_SIZE] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    float float_array[ARRAY_SIZE] = {1.1, 2.2, 3.3, 4.4, 5.5, 6.6, 7.7, 8.8, 9.9, 10.0};
    
    print_int_array(int_array, ARRAY_SIZE);
    printf("Sum: %d\n", sum_int_array(int_array, ARRAY_SIZE));
    
    print_float_array(float_array, ARRAY_SIZE);
    printf("Sum: %.2f\n", sum_float_array(float_array, ARRAY_SIZE));
    
    return 0;
}
```

### 5. Build Configuration Template

**build_config.m4:**
```c
dnl Build configuration with environment detection
define(`BUILD_TYPE', ifdef(`BUILD_TYPE', BUILD_TYPE, `DEBUG'))dnl
define(`COMPILER', ifdef(`COMPILER', COMPILER, `gcc'))dnl
define(`OPTIMIZATION', ifdef(`OPTIMIZATION', OPTIMIZATION, `O0'))dnl

/* Build Configuration */
#define BUILD_TYPE "BUILD_TYPE"
#define COMPILER "COMPILER"

ifelse(BUILD_TYPE, `DEBUG', `
#define OPTIMIZATION_LEVEL 0
#define ENABLE_ASSERTIONS 1
#define ENABLE_PROFILING 1
#define STACK_PROTECTION 1
', BUILD_TYPE, `RELEASE', `
#define OPTIMIZATION_LEVEL 3
#define ENABLE_ASSERTIONS 0
#define ENABLE_PROFILING 0
#define STACK_PROTECTION 0
', `
#define OPTIMIZATION_LEVEL 2
#define ENABLE_ASSERTIONS 1
#define ENABLE_PROFILING 0
#define STACK_PROTECTION 1
')dnl

ifelse(COMPILER, `gcc', `
#define COMPILER_SPECIFIC_ATTR __attribute__
#define FORCE_INLINE __attribute__((always_inline)) inline
#define NO_RETURN __attribute__((noreturn))
', COMPILER, `clang', `
#define COMPILER_SPECIFIC_ATTR __attribute__
#define FORCE_INLINE __attribute__((always_inline)) inline
#define NO_RETURN __attribute__((noreturn))
', `
#define COMPILER_SPECIFIC_ATTR
#define FORCE_INLINE inline
#define NO_RETURN
')dnl

/* Conditional compilation macros */
#if ENABLE_ASSERTIONS
#define ASSERT(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "Assertion failed: %s at %s:%d\n", \
                    #cond, __FILE__, __LINE__); \
            abort(); \
        } \
    } while(0)
#else
#define ASSERT(cond) do {} while(0)
#endif
```

### 6. Advanced Macro System

**advanced_macros.m4.h:**
```c
dnl Advanced macro system with recursive definitions
define(`RECURSION_LIMIT', `100')dnl

dnl Recursive macro for generating nested structures
define(`GENERATE_STRUCT', `
typedef struct $1_s {
    ifelse($#, 1, `
    int placeholder;
    ', $#, 2, `
    $2 data;
    ', `
    $2 data;
    struct $1_s* next;
    ')dnl
} $1_t;
')dnl

dnl Generate a series of related functions
define(`FUNC_SERIES', `
define(`COUNTER', 0)dnl
define(`GENERATE_FUNC', `
void function_`'incr(COUNTER)(void) {
    printf("Function number %d\n", COUNTER);
}
')dnl
define(`REPEAT', `ifelse($1, 0, , `GENERATE_FUNC()REPEAT(decr($1))')')dnl
REPEAT($1)
')dnl

/* Generated structures */
GENERATE_STRUCT(`node', `int')
GENERATE_STRUCT(`list_node', `char*', `next')

/* Generated function series */
FUNC_SERIES(5)

dnl Conditional feature macro
define(`FEATURE_BLOCK', `
#ifdef FEATURE_$1
void $1_init(void) {
    printf("Initializing $1\n");
}

void $1_cleanup(void) {
    printf("Cleaning up $1\n");
}
#endif
')dnl

FEATURE_BLOCK(`AUDIO')
FEATURE_BLOCK(`VIDEO')
FEATURE_BLOCK(`NETWORK')
```

## Usage Examples

### Compiling m4 Templates

```bash
# Basic usage
m4 config.m4.h > config.h

# With defines
m4 -D BUILD_TYPE=RELEASE -D COMPILER=clang build_config.m4 > build_config.h

# Multiple files
m4 -I include_dir main.m4.c > main.c

# With preprocessing
cpp -E -P input.m4.c | m4 > output.c
```

### Integration with Build Systems

**Makefile example:**
```makefile
%.h: %.m4.h
	m4 $(M4_DEFINES) $< > $@

%.c: %.m4.c
	m4 $(M4_DEFINES) $< > $@

config.h: config.m4.h
	m4 -D VERSION_MAJOR=$(VERSION_MAJOR) \
	   -D VERSION_MINOR=$(VERSION_MINOR) \
	   -D DEBUG_MODE=$(DEBUG) $< > $@
```

This comprehensive guide shows how m4 can be used as a powerful preprocessing tool for C code generation, configuration management, and conditional compilation. The macro system allows for sophisticated code generation patterns while maintaining readability and maintainability.
