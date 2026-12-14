### **Using `.SY`...`.YS` in Groff `-man`**  
The `.SY` (Synopsis Start) and `.YS` (Synopsis End) macros are **GNU extensions** for formatting **command synopses** in man pages. They create a block with:  
- **Bold command name**  
- **Hanging indentation** for continuation lines  
- **Disabled hyphenation/justification** (monospace-friendly)  

---

### **Syntax**
```groff
.SY command_name
[options] [arguments...]
.YS
```
**Key Features**:  
- `.SY` starts the synopsis; `.YS` ends it.  
- **No arguments** for `.SY` (command name goes on the next line).  
- **Line breaks** in the block are preserved.  

---

### **Example 1: Basic Command**
```groff
.SH SYNOPSIS
.SY command_name
.RB [ \-v ]
.RB [ \-o
.IR FILE ]
.YS
```
**Rendered Output**:  
```
SYNOPSIS
command_name [-v] [-o FILE]
```
- `command_name` is bold.  
- `-v` and `-o FILE` are roman/italic (using `.RB` and `.IR`).  

---

### **Example 2: Multi-Line Synopsis**
```groff
.SH SYNOPSIS
.SY command_name
.RB [ \-\-verbose ]
.RB [ \-\-output
.IR FILE ]
.RB [ \-\-limit
.IR NUMBER ]
.YS
```
**Rendered Output**:  
```
SYNOPSIS
command_name [--verbose]
[--output FILE]
[--limit NUMBER]
```
- Continuation lines are **indented to align** with the first bracket.  

---

### **Example 3: Complex Usage**
```groff
.SH SYNOPSIS
.SY tar
.B \-c
.RB [ \-f
.IR archive ]
.I files...
.YS
```
**Rendered Output**:  
```
SYNOPSIS
tar -c [-f archive] files...
```
- `-c` is bold (flag), `-f archive` mixes roman/italic, `files...` is italic.  

---

### **Key Rules**
1. **Command Name**:  
- Place on the line **after `.SY`** (not as an argument).  
- Format with `.B` if needed:  
```groff
.SY 
.B command_name
```

2. **Options/Arguments**:  
- Use **font macros** (`.RB`, `.IR`, etc.) inside the block.  
- **No `.PP`/`.TP`**: Breaks the synopsis flow.  

3. **Line Breaks**:  
- Each line is **preserved** (unlike `.TP`).  
- Indentation is automatic for continuations.  

---

### **Portability Notes**
- **GNU Only**: Not supported in BSD `mandoc` or classic AT&T `man`.  
- **Fallback**: Use `.B` + `.IP` for portable synopses:  
```groff
.SH SYNOPSIS
.B command_name
.IP \[bu] 2
.RB [ \-v ]
.IP \[bu] 2
.RB [ \-o
.IR FILE ]
```

---

### **Why Use `.SY`/`.YS`?**
- **Consistency**: Standardizes command synopses across GNU man pages.  
- **Readability**: Hanging indentation improves scannability.  
- **Hyphenation Control**: Prevents breaks in flags (`\-f`).  

---

### **Testing**
```sh
# Check rendering:
groff -man -T utf8 yourfile.1 | less

# PDF (GNU-only features work):
groff -man -T pdf yourfile.1 > output.pdf
```

---

### **Summary**
| Macro  | Purpose                          | Example                     |
|--------|----------------------------------|-----------------------------|
| `.SY`  | Start synopsis block             | `.SY` + `command_name`      |
| `.YS`  | End synopsis block               | `.YS`                       |
| `.RB`  | Bold + Roman alternation         | `.RB [ \-v ]` → `[-v]`      |
| `.IR`  | Italic + Roman alternation       | `.IR FILE` → `FILE`         |

**Best Practice**: Use `.SY`/`.YS` for GNU/Linux man pages; fall back to `.B` + `.IP` for BSD/macOS compatibility.