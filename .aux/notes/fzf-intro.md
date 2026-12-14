To use `fzf` for fuzzy text search from the command line:

### 1. **Basic usage (interactive)**

```sh
fzf
```

This launches `fzf`, and you can start typing to fuzzy-match lines from standard input.

### 2. **Example with a file**

```sh
cat file.txt | fzf
```

or

```sh
fzf < file.txt
```

This lets you fuzzy search lines from `file.txt`.

### 3. **Example with a command**

```sh
find . -type f | fzf
```

This lets you fuzzy search among files recursively.

### 4. **Search for a specific string**

You can type part of what you're looking for, and `fzf` will match it fuzzily. For example:

```
abc
```

will match:

* `alphabetic`
* `cabinet`
* `a_big_circle`
  Depending on how close they are.

### 5. **Bind to a key in shell (optional)**

You can bind fzf to `Ctrl+R` or `Alt+C`, etc., to enhance history and directory navigation.

For example, in Bash:

```sh
# Fuzzy search through history
bind '"\C-r": "$(fzf --height 40% --reverse --tac)\e\C-e"'
```

Let me know if you want to use it with file pickers, preview windows, or in scripts.
