Here’s a table listing Neovim’s registers, their types, and their purposes:  

| **Register** | **Type**       | **Purpose** |
|-------------|--------------|------------|
| `"` (unnamed)  | Default       | Stores the last yanked, deleted, or changed text (default for `p`/`P`). |
| `0` (yank)     | Read-only     | Stores the last yanked text (not affected by deletions). |
| `1`–`9` (delete) | Rotating      | Stores deleted/changed text (most recent in `"1`, older in `"2`, etc.). |
| `a`–`z`       | Named         | User-defined registers (lowercase overwrites, uppercase appends). |
| `:` (command)  | Read-only     | Stores the last executed Ex command (e.g., `:echo @:` to repeat). |
| `%` (filename) | Read-only     | Holds the current file’s path (e.g., `:e %` to reload). |
| `#` (alternate) | Read-only     | Holds the alternate file’s path (switch with `:e #`). |
| `.` (last insert) | Read-only | Stores the last inserted text (e.g., `".p` to paste it). |
| `_` (black hole) | Write-only  | Discards text (e.g., `"_dd` deletes without saving). |
| `+` (clipboard) | System        | Syncs with the system clipboard (paste with `"+p`). |
| `*` (primary)   | System        | Syncs with X11 primary selection (middle-click paste). |
| `~` (drop)      | Read-only     | Stores dragged/dropped text (GUI only). |
| `/` (search)    | Read-only     | Stores the last search pattern (e.g., `:let @/ = "foo"`). |
| `=` (expression) | Write-only  | Evaluates Vimscript (e.g., `"=5+5<CR>p` inserts `10`). |

---

### Key Notes:
- **System Clipboard**:  
  - `"+` (clipboard) and `"*` (primary) work if Neovim has `+clipboard` support (check with `:echo has('clipboard')`).  
  - On Linux, `"*` is the X11 primary (middle-click), while `"+` is the clipboard (Ctrl+V).  
  - On macOS/Windows, `"+` and `"*` are usually identical.  

- **Special Registers**:  
  - `"_`: Acts as `/dev/null` (e.g., `"_dd` deletes without cluttering registers).  
  - `"=`: Dynamically evaluates expressions (e.g., `"=strftime("%Y")<CR>p` inserts the current year).  

- **Inspection**:  
  View all registers with `:reg` or `:registers`.  

---

### Example Workflow:
1. **Copy to System Clipboard**:  
   ```vim
   "+yy   " Yank current line to clipboard
   ```
2. **Paste Last Search**:  
   ```vim
   /foo   " Search for 'foo'
"/p    " Paste the last searched term
```
3. **Append to Named Register**:  
```vim
"ayy   " Yank line to register 'a'
"Ayy   " Append next line to register 'a'
```

This table covers all built-in registers in Neovim (Vim-compatible). For more details, see `:help registers`.