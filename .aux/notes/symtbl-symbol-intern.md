To create a **symbol table** in C that maps strings to small integer identifiers (`symref_t`), you can use **interning**: every unique string gets a single canonical integer ID. This is commonly used in Scheme and Lisp implementations to make symbol equality fast.

---

## ✅ Goals Recap

You want:

* `typedef int symref_t` (an index or ID)
* A global table that maps `symref_t ↔ string`
* Interning: repeated uses of `"foo"` always give the same `symref_t`

---

## 🔧 Step-by-Step Symbol Table

### 1. Type Definitions

```c
typedef int symref_t;  // or int32_t, if you want to be explicit

#define MAX_SYMBOLS 4096

typedef struct {
const char* name;
size_t length;
} SymbolEntry;

static SymbolEntry symbol_table[MAX_SYMBOLS];
static int symbol_count = 0;
```

---

### 2. `symbol_intern`

```c
#include <string.h>
#include <stdlib.h>

symref_t symbol_intern(const char* name) {
size_t len = strlen(name);

// Search existing table
for (int i = 0; i < symbol_count; i++) {
if (symbol_table[i].length == len &&
memcmp(symbol_table[i].name, name, len) == 0) {
return i;  // already interned
}
}

// Add new symbol
if (symbol_count >= MAX_SYMBOLS) {
fprintf(stderr, "Symbol table overflow\n");
exit(1);
}

// Copy string into symbol table (immutably)
char* copy = malloc(len + 1);
memcpy(copy, name, len + 1);

symbol_table[symbol_count].name = copy;
symbol_table[symbol_count].length = len;

return symbol_count++;
}
```

---

### 3. `symbol_name(symref_t id)`

```c
const char* symbol_name(symref_t id) {
if (id < 0 || id >= symbol_count) return NULL;
return symbol_table[id].name;
}
```

---

### ✅ Usage

```c
symref_t sym_x = symbol_intern("x");
symref_t sym_y = symbol_intern("y");

assert(sym_x == symbol_intern("x")); // always true

printf("Symbol %d → name: %s\n", sym_x, symbol_name(sym_x));
```

---

## 🧠 Advantages

* Symbol comparison is just `==`
* Compact storage (`int` instead of full string)
* Can be easily garbage-collected later (optional)

---

## 🧪 Optional Improvements

* Use a hash table for faster lookup (`uthash`, `khash`, or custom)
* Add `symbol_hash(symref_t id)`
* Store metadata (line, scope, etc.) in `SymbolEntry`
* Make it thread-safe (mutex, atomic count)

---

Would you like this to be backed by a dynamic hash table instead of linear search?
