Absolutely! Here's a comprehensive guide to the **options for `:command`** in Vim and Neovim. These options control how your custom command behaves — from whether it takes a `!`, how it completes, whether it acts on a range of lines, and more.

---

## ✅ Full List of `:command` Options

| Option        | Purpose                                       |                                        |
| ------------- | --------------------------------------------- | -------------------------------------- |
| `-nargs=`     | Number of arguments (`0`, `1`, `?`, `*`, `+`) |                                        |
| `-bang`       | Allow optional `!` (e.g., `:MyCmd!`)          |                                        |
| `-range`      | Allow operating on a range of lines           |                                        |
| `-count`      | Accepts a numeric count via `:{count}`        |                                        |
| `-register`   | Allows a register prefix like `:MyCmd "a`     |                                        |
| `-bar`        | Allows \`                                     | \` command chaining after this command |
| `-complete=`  | Defines custom completion behavior for args   |                                        |
| `-addr=`      | Specifies how the range is interpreted        |                                        |
| `-keepscript` | Keeps command context for scripts (rare)      |                                        |

---

### 🔹 `-bang`: Optional `!` modifier

```vim
:command -bang Clear echo "Clearing!"<bang>
```

Usage:

```vim
:Clear     → "Clearing!"
:Clear!    → "Clearing!"
```

You can use `<bang>` in the body — it expands to `!` if given, otherwise empty.

---

### 🔹 `-range`: Operate on selected lines

```vim
:command -range Format echo "Formatting lines <line1> to <line2>"
```

Usage:

```vim
:Format          → Formats current line
:1,5Format       → Formats lines 1 to 5
:'<,'>Format     → Formats visually selected lines
```

You can use:

* `<range>`: The whole range (e.g., `1,5`)
* `<line1>`: Start line
* `<line2>`: End line

---

### 🔹 `-count`: Accepts a number (like `:5MyCmd`)

```vim
:command -count Multiply echo "Count is <count>"
```

Usage:

```vim
:Multiply        → Count is 0 (default)
:5Multiply       → Count is 5
```

---

### 🔹 `-register`: Accepts register prefix

```vim
:command -register YankMsg echo "Using register '<reg>'"
```

Usage:

```vim
:"aYankMsg       → Using register 'a'
```

* `<reg>` gives you the register used

---

### 🔹 `-bar`: Allows command chaining

```vim
:command -bar Hello echo "Hi"
```

Usage:

```vim
:Hello | echo "Done"
```

Without `-bar`, Vim would throw an error when `|` is used after.

---

### 🔹 `-complete=`: Custom argument completion

Tells Vim how to complete arguments for your command.

Examples:

```vim
:command -nargs=1 -complete=buffer UseBuffer :buffer <args>
:command -nargs=1 -complete=file Open :e <args>
:command -nargs=1 -complete=customlist,MyCompFunc MyCmd echo <args>
```

**Popular completion methods:**

| Value            | Completes...                                    |
| ---------------- | ----------------------------------------------- |
| `file`           | File names                                      |
| `buffer`         | Buffer names/numbers                            |
| `dir`            | Directory names                                 |
| `command`        | Vim commands                                    |
| `custom,{func}`  | Use function returning a space-separated string |
| `customlist,{f}` | Function returning a List                       |

---

### 🔹 `-addr=`: Address type for `-range`

This tells Vim what kind of object the range applies to.

```vim
:command -range -addr=lines FormatLines echo <line1> <line2>
```

Available types:

| Value       | Meaning                 |
| ----------- | ----------------------- |
| `lines`     | Lines of text (default) |
| `buffers`   | Buffers                 |
| `arguments` | Vim's arglist           |
| `quickfix`  | Quickfix entries        |

---

### 🔹 `-keepscript`: (rare)

Prevents context resets in scripts (advanced scripting, usually not needed).

---

## 🔍 Example Putting It All Together

```vim
command -nargs=+ -complete=file -range -bang -bar OpenFiles echo "Range: <range> Bang: <bang> Args: <args>"
```

---

## 🧠 Placeholders Recap

| Placeholder | Meaning                          |
| ----------- | -------------------------------- |
| `<args>`    | Full arguments string            |
| `<f-args>`  | Arguments as a List              |
| `<q-args>`  | Quoted string (preserves spaces) |
| `<line1>`   | Start of range                   |
| `<line2>`   | End of range                     |
| `<count>`   | Value passed with `:{count}`     |
| `<reg>`     | Register if `-register` used     |
| `<bang>`    | `!` if `!` was given, else empty |
| `<range>`   | Line range (e.g., `1,5`)         |

---

Would you like a reference snippet to generate commands dynamically using these flags from Lua or inside your vimrc?
