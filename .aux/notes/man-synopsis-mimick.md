### **Portable Alternative to `.SY`/`.YS`**  
Since `.SY`/`.YS` are **GNU extensions** and won’t work on BSD/macOS (`mandoc`), here’s how to format a command synopsis **portably** using standard `-man` macros:

---

### **1. Mimicking `.SY`/`.YS` Behavior**  
#### **Target Output** (Example for `tar(1)`):  
```
SYNOPSIS
tar -c [-f archive] files...
```

#### **Portable Implementation**  
```groff
.SH SYNOPSIS
.B tar
.B \-c
.RB [ \-f
.IR archive ]
.I files...
```
**Key Techniques**:  
1. **Bold for command/flags**: `.B` for `tar` and `-c`.  
2. **Alternating macros for options**:  
- `.RB [ \-f` → `[-f` (roman bracket + bold flag).  
- `.IR archive ]` → `archive]` (italic arg + roman bracket).  
3. **Italic for placeholders**: `.I files...`.  

---

### **2. Multi-Line Synopsis (Hanging Indent)**  
For complex commands (e.g., `git commit`):  
#### **Target Output**:  
```
SYNOPSIS
git commit [-a] [--message=<msg>]
[--amend] [--no-verify]
```

#### **Portable Code**:  
```groff
.SH SYNOPSIS
.B git commit
.RB [ \-a ]
.RB [ \-\-message=
.IR msg ]
.br
.RB [ \-\-amend ]
.RB [ \-\-no\-verify ]
```
**Tricks**:  
- Use `.br` to force line breaks.  
- **Align manually**: Continuation lines should start at the same column as the first `[`.  

---

### **3. Handling Subcommands (e.g., `apt-get`)**  
#### **Target Output**:  
```
SYNOPSIS
apt-get install <pkg>...
apt-get remove <pkg>...
```

#### **Portable Code**:  
```groff
.SH SYNOPSIS
.B "apt-get install"
.I pkg...
.br
.B "apt-get remove"
.I pkg...
```
**Note**: Quotes around `apt-get install` preserve the space.  

---

### **4. Font Style Cheat Sheet**  
| Element          | Macro              | Example                   |  
|------------------|--------------------|---------------------------|  
| Command name     | `.B`               | `.B tar` → **tar**        |  
| Flags            | `.B` + `\-`        | `.B \-c` → **-c**         |  
| Option arguments | `.I`               | `.I FILE` → *FILE*        |  
| Brackets         | `.R` or `.RB`      | `.RB [ \-f ]` → `[-f]`    |  
| Placeholders     | `.I`               | `.I pkg...` → *pkg...*    |  

---

### **5. Why Avoid `.SY`/`.YS`?**  
- **BSD/macOS (`mandoc`)**: Ignores `.SY`/`.YS`, breaking formatting.  
- **Classic Unix**: Lacks GNU extensions entirely.  

---

### **6. Testing Portability**  
```sh
# On BSD/macOS:
mandoc -T utf8 yourfile.1 | less

# On Linux:
groff -man -T utf8 yourfile.1 | less
```

---

### **7. Pro Tips**  
1. **Indentation**: Use `\ ` (backslash + space) for fine alignment:  
```groff
.B git commit
\ \ \ \ [\-a]
```
2. **Hyphenation**: Escape hyphens in flags (`\-v`).  
3. **Quotes**: Protect spaces in subcommands (`"apt-get"`).  

---

### **Full Example (tar)**  
```groff
.SH SYNOPSIS
.B tar
.B \-c
.RB [ \-f
.IR archive ]
.RB [ \-v ]
.I files...
.br
.B tar
.B \-x
.RB [ \-f
.IR archive ]
.RB [ \-C
.IR dir ]
```

**Renders As**:  
```
SYNOPSIS
tar -c [-f archive] [-v] files...
tar -x [-f archive] [-C dir]
```

---

### **Summary**  
- **Use `.B`/`.I`/`.RB`/`.IR`** instead of `.SY`/`.YS`.  
- **Manual line breaks** (`.br`) + **alignment** for multi-line synopses.  
- **Test on BSD** (`mandoc`) and GNU (`groff`) systems.  

This approach works **everywhere**, from Linux to macOS to legacy Unix!