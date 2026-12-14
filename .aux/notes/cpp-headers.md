C++ has a very large standard library, so here’s a categorized overview of the most important standard headers.

# Core language / utilities

| Header              | Purpose                       |
| ------------------- | ----------------------------- |
| `<utility>`         | move, pair, swap              |
| `<type_traits>`     | compile-time type logic       |
| `<concepts>`        | C++20 concepts                |
| `<tuple>`           | tuples                        |
| `<optional>`        | optional values               |
| `<variant>`         | tagged unions                 |
| `<any>`             | type-erased values            |
| `<expected>`        | expected/error values (C++23) |
| `<functional>`      | function wrappers, bind       |
| `<memory>`          | smart pointers, allocators    |
| `<new>`             | placement new                 |
| `<limits>`          | numeric limits                |
| `<compare>`         | spaceship operator            |
| `<source_location>` | source info                   |
| `<typeinfo>`        | RTTI                          |
| `<exception>`       | exceptions                    |
| `<stdexcept>`       | standard exceptions           |

---

# Containers

| Header            | Container                     |
| ----------------- | ----------------------------- |
| `<vector>`        | dynamic array                 |
| `<array>`         | fixed-size array              |
| `<deque>`         | double-ended queue            |
| `<list>`          | doubly linked list            |
| `<forward_list>`  | singly linked list            |
| `<set>`           | ordered set                   |
| `<map>`           | ordered map                   |
| `<unordered_set>` | hash set                      |
| `<unordered_map>` | hash map                      |
| `<stack>`         | stack adaptor                 |
| `<queue>`         | queue adaptor                 |
| `<span>`          | non-owning view               |
| `<mdspan>`        | multidimensional view (C++23) |

---

# Algorithms / ranges

| Header        | Purpose             |
| ------------- | ------------------- |
| `<algorithm>` | STL algorithms      |
| `<ranges>`    | ranges/views        |
| `<iterator>`  | iterators           |
| `<numeric>`   | accumulate, reduce  |
| `<execution>` | parallel algorithms |

---

# Strings / text

| Header          | Purpose                          |
| --------------- | -------------------------------- |
| `<string>`      | std::string                      |
| `<string_view>` | non-owning strings               |
| `<cstring>`     | C string functions               |
| `<charconv>`    | fast conversions                 |
| `<format>`      | modern formatting                |
| `<locale>`      | locales                          |
| `<codecvt>`     | encoding conversion (deprecated) |

---

# Streams / I/O

| Header        | Purpose                 |
| ------------- | ----------------------- |
| `<iostream>`  | cin/cout                |
| `<fstream>`   | file streams            |
| `<sstream>`   | string streams          |
| `<iomanip>`   | formatting manipulators |
| `<ios>`       | stream base             |
| `<streambuf>` | stream buffers          |
| `<cstdio>`    | C stdio                 |
| `<print>`     | print API (C++23)       |

---

# Filesystem

| Header         | Purpose                 |
| -------------- | ----------------------- |
| `<filesystem>` | paths/files/directories |

---

# Concurrency

| Header                 | Purpose             |
| ---------------------- | ------------------- |
| `<thread>`             | threads             |
| `<mutex>`              | mutexes             |
| `<shared_mutex>`       | shared locks        |
| `<atomic>`             | atomics             |
| `<future>`             | futures/promises    |
| `<condition_variable>` | thread signaling    |
| `<semaphore>`          | semaphores          |
| `<barrier>`            | synchronization     |
| `<latch>`              | countdown sync      |
| `<stop_token>`         | thread cancellation |

---

# Time / chrono

| Header     | Purpose           |
| ---------- | ----------------- |
| `<chrono>` | durations, clocks |
| `<ctime>`  | C time API        |

---

# Math / numerics

| Header       | Purpose                |
| ------------ | ---------------------- |
| `<cmath>`    | math functions         |
| `<numbers>`  | constants like pi      |
| `<complex>`  | complex numbers        |
| `<random>`   | RNG                    |
| `<ratio>`    | compile-time fractions |
| `<valarray>` | numeric arrays         |
| `<cfenv>`    | floating-point env     |

---

# Bit / low-level

| Header      | Purpose           |
| ----------- | ----------------- |
| `<bit>`     | bit operations    |
| `<bitset>`  | fixed bit arrays  |
| `<cstdint>` | fixed-width ints  |
| `<climits>` | integer limits    |
| `<cstddef>` | size_t, nullptr_t |
| `<cstdlib>` | malloc, getenv    |
| `<cassert>` | assert            |
| `<csignal>` | signals           |

---

# Coroutines

| Header        | Purpose           |
| ------------- | ----------------- |
| `<coroutine>` | coroutine support |

---

# Reflection / diagnostics

| Header         | Purpose                              |
| -------------- | ------------------------------------ |
| `<stacktrace>` | stack traces                         |
| `<debugging>`  | debugging support (future/proposals) |

---

# C compatibility headers

C headers with `c` prefix:

| C++ Header  | C Equivalent |
| ----------- | ------------ |
| `<cstdio>`  | `stdio.h`    |
| `<cstdlib>` | `stdlib.h`   |
| `<cstring>` | `string.h`   |
| `<cmath>`   | `math.h`     |
| `<cctype>`  | `ctype.h`    |
| `<cerrno>`  | `errno.h`    |

etc.

---

# Commonly used subset

Most C++ programs heavily use:

```cpp id="3jlwmv"
#include <iostream>
#include <vector>
#include <string>
#include <memory>
#include <algorithm>
#include <ranges>
#include <map>
#include <unordered_map>
#include <functional>
#include <optional>
```

---

# Header naming conventions

Modern C++ headers:

```text id="jlwm46"
<vector>
<string>
<iostream>
```

Old C headers:

```text id="yjlwmq"
<stdio.h>
<string.h>
```

Prefer modern forms.

---

# Freestanding vs hosted

Some headers are available even without OS/runtime support:

* `<type_traits>`
* `<utility>`
* `<concepts>`

Others require a hosted environment:

* `<filesystem>`
* `<thread>`
* `<iostream>`

Important for:

* kernels
* embedded
* freestanding runtimes

---

# Useful references

Official reference:

[cppreference Standard Library Headers](https://en.cppreference.com/w/cpp/header?utm_source=chatgpt.com)

Draft standard:

[C++ Draft Standard Library Clauses](https://eel.is/c++draft/library?utm_source=chatgpt.com)
