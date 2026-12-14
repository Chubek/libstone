[FZF Will CHANGE How You Work (overview tutorial)](https://www.youtube.com/watch?pp=0gcJCdgAo7VqN5tD&v=MvLQor1Ck3M&utm_source=chatgpt.com)

Here’s a concise but robust look at **fzf(1)**—the command-line fuzzy finder—including its core options and usage patterns.

---

## 📘 Synopsis & Description

```bash
fzf [options]
```

`,fzf` reads from stdin (or starts a built-in file list if input is a TTY) and provides an interactive fuzzy-search interface. ([man.archlinux.org][1])

---

## 🔍 Core Search Modes & Matching

* `-x`, `--extended` (default): supports space-delimited queries with modifiers
* `-e`, `--exact`: exact substring matching
* `-i`: case-insensitive; smart-case by default—automatically case-sensitive if query has uppercase ([man.archlinux.org][1], [github.com][2])
* `+i`: enforce case-sensitive
* `--literal`: disable Unicode normalization
* `--algo TYPE`:

* `v2` (default): optimal scoring
* `v1`: faster but lower-scoring ([man.archlinux.org][1])

---

## 🧮 Field-Based Search

Useful for structured text or CSV-like entries:

* `-n`, `--nth=...`: restrict search to specific fields
* `--with-nth=...`: display only certain fields
* `-d`, `--delimiter=STR`: define field separator ([github.com][3], [manpages.ubuntu.com][4])

---

## 🎯 Matching Syntax (in extended mode)

* `'query`: force exact match
* `^prefix`, `suffix$`: anchored match
* Unescaped spaces split terms (e.g. `foo bar`) ([manpages.ubuntu.com][4])

---

## 🛠 UI Configuration Options

* `--layout=[default|reverse|reverse-list]`: panel placement
* `--height=VAL`: terminal percentage or fixed lines
* `--margin=...`, `--padding=...`: positioning
* `--border[=style]`: frame the interface
* `--info=[inline|default]`: status display
* `--prompt=STR`, `--pointer=CHAR`, `--marker=CHAR`: customize visuals ([qmacro.org][5], [thevaluable.dev][6])

---

## 🖼 Previews & Interactivity

* `--preview=CMD`: run CMD for highlighted entry (`{}` placeholder)
* `--preview-window=OPT`: size/positioning (e.g. split, hidden)&#x20;
* `--bind=KEY:ACTION`: bind keys (e.g. toggle preview, reload source, execute) ([thevaluable.dev][6])

---

## ⌨ Shell Integration

Default key bindings (via installer):

* `Ctrl‑T`: file path picker
* `Ctrl‑R`: search shell history
* `Alt‑C`: jump to directory
* `**<TAB>`: fuzzy completion ([pragmaticpineapple.com][7])

---

## ⚙ Environmental Defaults

* `FZF_DEFAULT_COMMAND`: command run when stdin is TTY
* `FZF_DEFAULT_OPTS`: global default flags ([manpages.ubuntu.com][4])

---

## ✅ Exit Codes

* `0`: selection made
* `1`: no match
* `130`: aborted (Ctrl‑C/Esc) ([matt-a-bennett.github.io][8], [manpages.ubuntu.com][4])

---

### 🛠 Quick Example

```bash
# use fzf to pick a file, preview it with 'bat', then open in vim
vim "$(fzf \
  --height=40% --layout=reverse \
  --preview 'bat --style=numbers --color=always {}' \
  --bind 'ctrl-p:toggle-preview')"
```

---

Feel free to ask if you'd like a more tailored script, demo of key bindings, shell integration tips, or how to combine `fzf` with other CLI tools!

[1]: https://man.archlinux.org/man/fzf.1.en?utm_source=chatgpt.com "fzf(1) - Arch Linux manual pages"
[2]: https://github.com/junegunn/fzf?utm_source=chatgpt.com "junegunn/fzf: :cherry_blossom: A command-line fuzzy finder - GitHub"
[3]: https://github.com/junegunn/fzf/blob/master/doc/fzf.txt?utm_source=chatgpt.com "fzf/doc/fzf.txt at master · junegunn/fzf - GitHub"
[4]: https://manpages.ubuntu.com/manpages/focal/en/man1/fzf.1.html?utm_source=chatgpt.com "fzf - a command-line fuzzy finder - Ubuntu Manpage"
[5]: https://qmacro.org/blog/posts/2021/02/02/fzf-the-basics-part-1-layout/?utm_source=chatgpt.com "fzf - the basics part 1 - layout - DJ Adams"
[6]: https://thevaluable.dev/practical-guide-fzf-example/?utm_source=chatgpt.com "A Practical Guide to fzf: Building a File Explorer - The Valuable Dev"
[7]: https://pragmaticpineapple.com/four-useful-fzf-tricks-for-your-terminal/?utm_source=chatgpt.com "4 Useful fzf Tricks for Your Terminal | Pragmatic Pineapple"
[8]: https://matt-a-bennett.github.io/fzf_launcher/fzf_launcher.html?utm_source=chatgpt.com "Using FZF to select files for any program or command"
Certainly! `fzf` is a powerful command-line fuzzy finder that allows you to quickly search and filter through lists of items. Here's a comprehensive tutorial to get you started:

---

### **Basic Usage**
The simplest way to use `fzf` is to pipe a list of items into it:
```bash
ls | fzf
```
- This will display the output of `ls` in an interactive list.
- You can type text to filter the items and press `Enter` to select one.

---

### **Keybindings**
Inside `fzf`, you can use the following keybindings:
- **Up/Down**: Navigate the list.
- **Tab**: Mark multiple entries.
- **Shift + Tab**: Unmark entries.
- **Enter**: Confirm selection.
- **Ctrl + C**: Cancel selection and exit.
- **Ctrl + R**: Reverse search (useful for searching command history).

---

### **Advanced Features**

#### 1. **Preview Window**
You can enable a preview window to see the content of files or the result of commands:
```bash
fzf --preview "cat {}"
```
- `{}` is replaced by the selected item.

#### 2. **Search Modes**
- **Exact match**: `'word` (single quotes)
- **Prefix match**: `^word`
- **Suffix match**: `word$`
- **Contain match**: `word` (default mode)
- **Fuzzy match**: `wo` (matches "word" or any sequence containing "wo")

#### 3. **Filtering**
Use `--filter` to non-interactively filter results:
```bash
echo -e "apple\nbanana\ncherry" | fzf --filter=apple
```
- Outputs `apple` directly without opening the interactive interface.

#### 4. **Multi-select**
Enable multi-select mode with `--multi`:
```bash
echo -e "apple\nbanana\ncherry" | fzf --multi
```
- Use `Tab` to select multiple items.

---

### **Integration with Commands**

#### 1. **Search Command History**
Integrate with the shell to search and execute commands from history:
```bash
history | fzf | cut -d ' ' -f4-
```

#### 2. **Find and Edit Files**
Search for files and open them in an editor:
```bash
find . -type f | fzf | xargs nano
```

#### 3. **Kill Processes**
Search and kill processes interactively:
```bash
ps aux | fzf | awk '{print $2}' | xargs kill
```

#### 4. **Git Integration**
- Checkout a branch:
```bash
git branch | fzf | xargs git checkout
```
- Search commits:
```bash
git log --oneline | fzf
```

---

### **Customization**

#### 1. **Default Command**
You can specify a default command for `fzf` to use when no input is provided:
```bash
export FZF_DEFAULT_COMMAND="find . -type f"
```

#### 2. **Keybindings**
Add custom keybindings by sourcing the fzf shell scripts:
```bash
source /usr/share/fzf/shell/key-bindings.bash
```

#### 3. **Config File**
You can create a configuration file to set your preferences:
```bash
vim ~/.fzf.conf
```
Example configuration:
```
--preview 'cat {}'
--multi
--bind 'ctrl-a:select-all'
```

---

### **Common Options**

| Option             | Description                              |
|--------------------|------------------------------------------|
| `--multi`          | Enable multi-select mode.               |
| `--preview`        | Show preview window.                    |
| `--bind`           | Bind custom keybindings.                |
| `--query`          | Start with a given query.               |
| `--filter`         | Non-interactive mode.                   |
| `--height`         | Set the height of the fzf window.       |
| `--color`          | Customize colors.                       |
| `--reverse`        | Show results in reverse order.          |

---

### **Examples**

#### 1. Search for a file and open it in Vim:
```bash
find . -type f | fzf | xargs vim
```

#### 2. Search command history and execute:
```bash
history | fzf | xargs -I{} bash -c "{}"
```

#### 3. Preview file contents:
```bash
find . -type f | fzf --preview "cat {}"
```

#### 4. Find a process and kill it:
```bash
ps aux | fzf | awk '{print $2}' | xargs kill
```

---

`fzf` is incredibly versatile and can be adapted to fit almost any workflow. Experiment with different options and integrations to make it work for you!