Here’s a **comprehensive guide to hyphenation** in Groff’s `-man` macros and Groff in general, covering rules, escapes, and practical usage:

---

### **1. Hyphenation Basics in Groff**
Groff hyphenates words to improve text justification. Key concepts:
- **Soft Hyphen (`\%`)**  
- Invisible unless a word breaks at the end of a line.  
- Example: `hy\%phen\%ate` → may render as `hy-` + `phenate`.  
- **Hard Hyphen (`\-`)**  
- Always visible, **non-breaking** (word won’t split).  
- Example: `non\-breaking` → stays as "non-breaking".  
- **Normal Hyphen (`-`)**  
- Treated as a **hyphenation hint** (Groff may break here *or* ignore it).  

---

### **2. Hyphenation in `-man` Macros**
#### **Special Cases for Man Pages**
- **Flags/Options**: Always use `\-` (non-breaking):  
```groff
.B \-v  \-\-verbose  # Correct: renders "-v --verbose"
```
- **Technical Terms**: Use `\%` for breakable long words:  
```groff
multi\%thread\%ing  # May break as "multi-" + "threading".
```
- **Filenames/Paths**: Use `\-` or `\&` to avoid breaks:  
```groff
/usr/bin/\-my\%script  # Mixed usage.
```

#### **Disabling Hyphenation**
- **Globally**: Set register `HY` to `0`:  
```groff
.nr HY 0  # Disable hyphenation for entire document.
```
- **Locally**: Use `\%` and `\-` strategically.

---

### **3. Hyphenation Control in Raw Groff**
For advanced documents (not `-man`), Groff provides finer control:
- **`.hw`** (hyphenation exceptions):  
```groff
.hw Git-Hub  # Prevent "Git-Hub" from breaking.
```
- **`.hym`** (hyphenation margin):  
```groff
.hym 2n  # Minimum chars before/after a hyphen.
```
- **`.hy`** (hyphenation mode):  
```groff
.hy 0  # Disable hyphenation (same as .nr HY 0).
```

---

### **4. Hyphenation vs. Minus Signs**
- **Minus Sign (`\-` in math)**:  
Use Groff’s math mode for correct rendering:  
```groff
\(mi  # Renders as "−" (Unicode minus).
```
- **Example**:  
```groff
Temperature: \-10\(de C  # Avoids breaking "10" and "C".
```

---

### **5. Portability Notes**
- **`\%` and `\-`**: Work in all Groff versions (`man`, `mom`, `ms`).  
- **`mandoc` (BSD/macOS)**: Supports `\%` but ignores GNU extensions like `.hw`.  

---

### **6. Practical Examples**
#### **Man Page Snippet**
```groff
.SH DESCRIPTION
.PP
This command supports multi\%thread\%ing and
non\-blocking I/O. Use
.B \-f
for config files like
.B \&.bashrc
or
.B /usr/share/\-app\%config.
```

**Rendered Output**:  
```
This command supports multi-
threading and non-blocking I/O. Use -f 
for config files like .bashrc or 
/usr/share/appconfig.
```

#### **Raw Groff Document**
```groff
.hw Linux-Shell
.nr HY 1
This Linux\-Shell doc\%u\%ment dem\%on\%strates hyphen\%ation.
```
**Effect**:  
- "Linux-Shell" won’t break.  
- "document" may break as "doc-" + "ument".  

---

### **7. Summary Table**
| Escape/Command | Purpose                          | Example               |
|----------------|----------------------------------|-----------------------|
| `\%`           | Soft hyphen (breakable)          | `hy\%phen` → "hy-phen"|
| `\-`           | Hard hyphen (non-breaking)       | `non\-stop`           |
| `-`            | Normal hyphen (breakable)        | `state-of-the-art`    |
| `.nr HY 0`     | Disable hyphenation globally     |                       |
| `.hw`          | Hyphenation exceptions           | `.hw Git-Hub`         |

---

### **8. Pro Tips**
1. **Man Pages**:  
- Use `\-` for **flags** (`-v`).  
- Use `\%` for **long technical terms** (`back\%end`).  
2. **Raw Groff**:  
- Use `\.hw` for phrases like "Open-Source".  
3. **Testing**:  
```sh
echo "hy\%phen\%ation" | groff -man -T utf8 | less
```

---

### **When to Hyphenate?**
- **Do**: Compound words (`multi\%threaded`), long identifiers.  
- **Don’t**: Flags (`\-v`), filenames (`\&.bashrc`), math (`\(mi`).  

Hyphenation rules ensure your documents look polished **both in terminals and PDFs**.