You're absolutely right! **`mandoc`** (used by BSD, macOS, and some Linux distros) only supports the classic `.BR` macro for cross-references, not GNU's `.MR`. Here’s a **portable, `mandoc`-compatible** approach with best practices:

---

### **1. Portable Cross-Reference (`.BR`)**
```groff
.SH SEE ALSO
.BR m4 (1),
.BR grep (1),
.BR printf (3),
.BR groff (7)
```
**Works everywhere**:  
- BSD/macOS (`mandoc`), GNU `groff`, and legacy Unix.  
- Renders as: `m4(1), grep(1), printf(3), groff(7)`.

---

### **2. GNU-Only Hyperlink (Avoid for Portability)**
```groff
.\" WARNING: Only works in GNU groff, not mandoc!
.MR m4 1 ,
.MR grep 1
```
**Avoid this** if targeting BSD/macOS or mixed environments.

---

### **3. Add Descriptions (`.TP` + `.BR`)**
For clarity (still `mandoc`-compatible):
```groff
.SH SEE ALSO
.TP
.BR m4 (1)
Macro processor used by autoconf.
.TP
.BR groff (7)
GNU roff formatter.
```
**Renders as:**  
```
SEE ALSO
m4(1)
Macro processor used by autoconf.
groff(7)
GNU roff formatter.
```

---

### **4. Escape Special Characters**
- **Hyphens**: `git\-checkout(1)` → `.BR git\-checkout (1)`  
- **Dots**: `.bashrc(5)` → `.BR \&.bashrc (5)`  
- **Spaces**: `unix command(1)` → `.BR "unix command" (1)`

---

### **5. Web Links (GNU-only, Use Sparingly)**
```groff
.\" GNU extension, fails in mandoc
.UR https://man7.org/linux/man\-pages
Linux man\-pages online
.UE
```
**Alternative**: Just print the URL if `mandoc` support is needed:
```groff
.B https://man7.org/linux/man\-pages
```

---

### **Full Portable Example**
```groff
.SH SEE ALSO
.BR m4 (1),
.BR gcc (1),
.BR make (1),
.BR libc (7),
.BR \&.bashrc (5),
.BR git\-checkout (1),
.TP
.BR groff (7)
For advanced formatting.
.TP
.B https://man7.org
Online manual pages.
```

---

### **Key Rules for `mandoc` Compatibility**
1. **Use `.BR` exclusively** for cross-references.  
2. **Avoid GNU extensions** (`.MR`, `.UR`, `.UE`).  
3. **Escape special chars**: `\-`, `\&.`, `" "`.  
4. **For URLs**: Either:  
- Use raw text (no hyperlink).  
- Conditionalize with `.if` (advanced).  

---

### **Testing**
- **BSD/macOS**:  
```sh
mandoc -T utf8 yourfile.1 | less
```
- **GNU/Linux**:  
```sh
groff -man -T utf8 yourfile.1 | less
```

---

### **Why This Matters**
- `.BR` is **universal** (POSIX-compliant).  
- `mandoc` is **strict** and ignores GNU extensions.  
- Escape rules prevent formatting breaks.  

Need a **conditional macro** to handle GNU/BSD differences? Let me know!