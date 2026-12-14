In Vim (and Neovim), the `:command` command is used to **define custom user commands**. The `-nargs` flag and its variants control **how many arguments** your new command accepts. Understanding it is crucial for writing flexible commands.

---

## 🔹 Syntax Recap

```vim
:command [-nargs={x}] [-complete={method}] [-range] [-bang] ... {CmdName} {CmdDefinition}
```

---

## 🧩 `-nargs` — Number of Arguments

Specifies how many arguments your command accepts.

### Possible values:

| Value | Meaning                                                   |
| ----- | --------------------------------------------------------- |
| `0`   | Accepts **no arguments** (default)                        |
| `1`   | Accepts **exactly one** argument                          |
| `?`   | Accepts **zero or one** argument                          |
| `*`   | Accepts **zero or more** arguments (space-separated list) |
| `+`   | Accepts **one or more** arguments                         |

---

## 🧪 Examples

### 🔸 `-nargs=0`: No args allowed

```vim
:command -nargs=0 SayHello echo "Hello"
```

Usage:

```vim
:SayHello
```

Invalid:

```vim
:SayHello world  "❌ Error: doesn't take args"
```

---

### 🔸 `-nargs=1`: Exactly 1 arg

```vim
:command -nargs=1 Greet echo "Hello, <args>"
```

Usage:

```vim
:Greet Alice     "→ Hello, Alice"
```

Invalid:

```vim
:Greet           "❌ Missing arg"
:Greet A B       "❌ Too many args"
```

---

### 🔸 `-nargs=*`: Zero or more args

```vim
:command -nargs=* EchoArgs echo "Args: <args>"
```

Usage:

```vim
:EchoArgs one two three   "→ Args: one two three"
:EchoArgs                 "→ Args: "
```

---

### 🔸 `-nargs=+`: One or more args

```vim
:command -nargs=+ RunCmd echo "Running: <args>"
```

Usage:

```vim
:RunCmd ls -l             "→ Running: ls -l"
:RunCmd                   "❌ Requires at least one arg"
```

---

## 🧠 Inside the command body

### Special placeholders:

| Placeholder | Meaning                           |
| ----------- | --------------------------------- |
| `<args>`    | All arguments as a string         |
| `<f-args>`  | Arguments as a list of strings    |
| `<q-args>`  | Quoted string (preserves spacing) |

Example:

```vim
:command -nargs=* ShowArgs echo join(<f-args>, ", ")
```

---

## ✅ Summary

| `-nargs` | Meaning      | Accepts       | Notes                       |
| -------- | ------------ | ------------- | --------------------------- |
| `0`      | No arguments | `()`          | Default                     |
| `1`      | Exactly one  | `foo`         | Error if more or less       |
| `?`      | Zero or one  | `()` or `bar` | Good for optional params    |
| `*`      | Zero or more | `a b c`       | Great for flexible commands |
| `+`      | One or more  | `x`, `x y`    | Disallows empty input       |

---

Would you like a cheat-sheet for all `:command` options like `-complete`, `-range`, or `-bang` too?
