Here are **20 practical `fzf` CLI examples**, sourced from tutorials and community scripts. They’ll help you harness its power for navigation, searching, Git, Docker, previews, and more:

---

## 🖥️ File & Directory Navigation

1. **Select a file and open with your editor**

```bash
vim "$(fzf)"
```

([devtoolhub.com][1])

2. **Copy a selected file to another directory**

```bash
cp "$(find . -type f | fzf)" /target/dir/
```

([christiandreschler9.wixsite.com][2])

3. **Change to a selected directory**

```bash
cd "$(find . -type d | fzf)"
```

([reddit.com][3])

4. **`ALT-C` bound: fuzzy‑cd into directories**
Press `Alt+C` (after install) for interactive `cd`.
([pragmaticpineapple.com][4])

---

## 🔍 Process & Command Management

5. **Fuzzy search your shell history**

```bash
history | fzf
```

([akashrajpurohit.com][5])

6. **Search processes and kill selected one**

```bash
ps aux | fzf | awk '{print $2}' | xargs kill
```

([tutorialspoint.com][6])

7. **Autocomplete processes via `kill‑SIGNAL <TAB>`**
Hit `<TAB>` after `kill -9 ` to pick a PID interactively.
([baeldung.com][7], [linuxuprising.com][8])

8. **Fuzzy `CTRL‑R` history search**
Press `Ctrl+R`, then type to search your history.
([linuxuprising.com][8], [akashrajpurohit.com][5])

---

## 🧩 Multi‑Selection & Output

9. **Select multiple files and save to list**

```bash
find . -type f | fzf --multi > selected.txt
```

([reddit.com][9])

10. **Return multi-selection to shell array (in zsh)**
Useful for handling filenames with spaces.
([baeldung.com][7], [reddit.com][9])

---

## 🧠 Search with Previews

11. **Preview file contents while browsing**

```bash
fzf --preview 'cat {}'
```

([reddit.com][10])

12. **Use `bat` for colored previews**

```bash
fzf --preview 'bat --style=numbers --color=always {}'
```

([pragmaticpineapple.com][4])

13. **Search text in files via `ripgrep` + preview**

```bash
rg --files-with-matches "$1" | \
    fzf --preview 'rg --color=always -C10 "'"$1"'" {}'
```

([reddit.com][11])

14. **Interactive `ripgrep` launcher with reload and vim**
Community script for live searching and opening in Vim.
([reddit.com][12])

---

## 🧑‍💻 Git & Shell Integration

15. **Checkout Git branch with preview**

```bash
git branch | fzf --preview 'git show --color=always {-1}'
--bind 'enter:become(git checkout {-1})'
```

([junegunn.github.io][13])

16. **Simple Git branch picker alias**

```bash
alias gcb='git branch | fzf | cut -c3- | xargs git checkout'
```

([junegunn.github.io][13])

17. **Stage selected Git files**

```bash
git status -s | fzf | awk '{print $2}' | xargs git add
```

([tutorialspoint.com][6])

18. **Browse and preview `tldr` commands**

```bash
tldr --list | fzf --preview 'tldr {1} --color=always'
--preview-window=right,70% | xargs tldr
```

([reddit.com][14])

---

## 🐳 Docker & CLI Tools

19. **Select Docker container for `exec`**

```bash
alias de='docker exec -it $(docker ps --format "{{.Names}}" \
      | fzf --prompt="Choose container: ") bash'
```

([reddit.com][15])

20. **General CLI launcher via `compgen`**

```bash
compgen -c | sort -u | fzf | xargs lnch
```

([reddit.com][16])

---

These 20 examples are a strong foundation—covering navigation, history, processes, file previews, Git, Docker, and more. Let me know if you'd like deeper dives or custom adaptations!

[1]: https://devtoolhub.com/what-is-fzf-the-ultimate-command-line-fuzzy/?utm_source=chatgpt.com "What is fzf? The Ultimate Command-Line Fuzzy - DevToolHub"
[2]: https://christiandreschler9.wixsite.com/linux-with-chris/post/fzf-a-command-line-fuzzy-finder?utm_source=chatgpt.com "Fzf: a command-line fuzzy finder"
[3]: https://www.reddit.com/r/commandline/comments/iqq3x1?utm_source=chatgpt.com "What are your best fzf functions?"
[4]: https://pragmaticpineapple.com/four-useful-fzf-tricks-for-your-terminal/?utm_source=chatgpt.com "4 Useful fzf Tricks for Your Terminal | Pragmatic Pineapple 🍍"
[5]: https://akashrajpurohit.com/blog/fzf-the-ultimate-linux-productivity-tool/?utm_source=chatgpt.com "FZF: The Ultimate Linux Productivity Tool | Akash Rajpurohit"
[6]: https://www.tutorialspoint.com/introduction-to-fzf-command-in-linux?utm_source=chatgpt.com "Introduction to fzf command in Linux"
[7]: https://www.baeldung.com/linux/fzf-command?utm_source=chatgpt.com "Introduction to fzf command | Baeldung on Linux"
[8]: https://www.linuxuprising.com/2021/03/a-quick-introduction-to-fzf-interactive.html?utm_source=chatgpt.com "A Quick Introduction To fzf (Interactive Command-Line Fuzzy Finder) - Linux Uprising Blog"
[9]: https://www.reddit.com/r/zsh/comments/iiqx1p?utm_source=chatgpt.com "Select multiple entries with fzf and save the result to an array."
[10]: https://www.reddit.com/r/vim/comments/fsrpeq?utm_source=chatgpt.com "fzf❤preview"
[11]: https://www.reddit.com/r/commandline/comments/fu6zzp?utm_source=chatgpt.com "Search file content with fzf"
[12]: https://www.reddit.com/r/commandline/comments/mnazoi?utm_source=chatgpt.com "Advanced fzf examples"
[13]: https://junegunn.github.io/fzf/getting-started/?utm_source=chatgpt.com "fzf: Getting Started | junegunn.choi."
[14]: https://www.reddit.com/r/commandline/comments/yjg1fb?utm_source=chatgpt.com "Example-based cheat sheets from the command line"
[15]: https://www.reddit.com/r/programming/comments/11y9zlq?utm_source=chatgpt.com "So you've installed `fzf`. Now what?"
[16]: https://www.reddit.com/r/commandline/comments/12cqix8?utm_source=chatgpt.com "Noob question, how to launch an app using fzf?"
Here are 30 examples of how a systems programmer might use `fzf(1)` (a fuzzy finder CLI tool) for efficient workflow:

### File Navigation
1. **Find and open files**: `fzf | xargs -r nano`
2. **Navigate source directories**: `find src -type f | fzf`
3. **Preview files before opening**: `fzf --preview 'cat {}'`

### Searching Logs
4. **Search log files**: `cat /var/log/syslog | fzf`
5. **Tail logs interactively**: `tail -f /var/log/syslog | fzf`
6. **Search specific errors in logs**: `grep 'ERROR' /var/log/syslog | fzf`

### Command History
7. **Search command history**: `history | fzf`
8. **Execute picked command**: `eval $(history | fzf | cut -d ' ' -f4-)`

### Process and System Management
9. **Find and kill processes**: `ps aux | fzf | awk '{print $2}' | xargs -r kill`
10. **Search running containers**: `docker ps | fzf`
11. **Search system services**: `systemctl list-units | fzf`

### Git Workflow
12. **Checkout branches interactively**: `git checkout $(git branch | fzf)`
13. **Search commits**: `git log --oneline | fzf`
14. **Interactive stash management**: `git stash list | fzf`

### File and Directory Manipulation
15. **Move files with fuzzy selection**: `mv $(fzf)`
16. **Delete files interactively**: `rm $(fzf)`
17. **Search and copy files**: `cp $(fzf) /destination`

### System Configuration
18. **Edit configuration files**: `find /etc -type f | fzf | xargs -r nano`
19. **Search aliases and functions in shell profiles**: `cat ~/.bashrc | fzf`
20. **Find environment variables**: `env | fzf`

### Network and Connectivity
21. **Search active connections**: `netstat -tupln | fzf`
22. **Search SSH hosts**: `cat ~/.ssh/config | fzf | awk '{print $2}' | xargs -r ssh`
23. **Filter network logs**: `tcpdump -nn | fzf`

### Package and Dependency Management
24. **Search installed packages**: `dpkg -l | fzf`
25. **Search libraries in linker paths**: `ldconfig -p | fzf`
26. **Search Python modules**: `pip list | fzf`

### Miscellaneous
27. **Search for TODOs in codebase**: `grep -r TODO src | fzf`
28. **Interactive grep**: `grep -r 'pattern' . | fzf`
29. **Search cron jobs**: `crontab -l | fzf`
30. **Run scripts interactively**: `find scripts -type f -executable | fzf | xargs -r sh`

These examples showcase how `fzf` can be integrated into various aspects of systems programming. It streamlines tasks like file navigation, log searching, process management, and interacting with version control systems or network resources.