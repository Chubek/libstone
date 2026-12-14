Here’s a **detailed guide** on using the `.TQ` macro in Groff’s `-man` package, with examples and best practices:

---

### **What is `.TQ`?**
- **Purpose**: Supplemental tag for `.TP` (Tagged Paragraph) macros.  
- **Use Case**: When a single `.TP` tag needs **multiple lines of descriptions** or **additional sub-options**.  
- **GNU Extension**: Not available in classic AT&T `man` or BSD `mandoc`.

---

### **Syntax**
```groff
.TP [indent]
Primary tag text
Description for the primary tag.
.TQ
Secondary tag text
Description for the secondary tag.
```

---

### **Key Features**
1. **Continuation of `.TP`**:  
- Must follow a `.TP` macro.  
- Shares the **same indentation** as the parent `.TP`.  
2. **No Standalone Use**: Always paired with `.TP`.  
3. **Visual Output**: Renders like an indented sub-item under the main tag.

---

### **Example 1: Command Options**
```groff
.SH OPTIONS
.TP
.B \-v, \-\-verbose
Enable verbose output. May slow down execution.
.TQ
.B \-\-verbose=LEVEL
Set verbosity level (1-3). Default is 1.
```

**Rendered Output**:
```
OPTIONS
-v, --verbose
Enable verbose output. May slow down execution.
--verbose=LEVEL
Set verbosity level (1-3). Default is 1.
```

---

### **Example 2: Nested Parameters**
```groff
.SH CONFIGURATION
.TP
.B timeout=NUM
Set operation timeout in seconds.
.TQ
.B timeout=inf
Disable timeout (run indefinitely).
```

**Rendered Output**:
```
CONFIGURATION
timeout=NUM
Set operation timeout in seconds.
timeout=inf
Disable timeout (run indefinitely).
```

---

### **Advanced Usage**
#### **Mixed Fonts in Tags**
Use `.B`/`.I` within `.TQ` for formatted tags:
```groff
.TP
.BI "\-f " FILE
Input file (required).
.TQ
.BI "\-o " DIR
Output directory (default: ./out).
```

#### **Multi-Line Descriptions**
Add `.PP` after `.TQ` for complex descriptions:
```groff
.TP
.B \-\-debug
Enable debug mode.
.TQ
.B \-\-debug=LEVEL
.PP
Set debug level (1-5):
.IP 1 5
Basic logs.
.IP 5
Full trace.
```

---

### **Portability Notes**
1. **Avoid if targeting BSD/macOS**:  
- `.TQ` is **GNU-specific** and ignored by `mandoc`.  
- Workaround: Use multiple `.TP` with manual alignment.  
2. **Fallback for Legacy Systems**:  
```groff
.TP
.B \-v
Verbose mode.
.TP
.B \-\-verbose
Alias for \-v.
```

---

### **Why Use `.TQ`?**
- **Cleaner Docs**: Groups related options under a single visual block.  
- **Maintainability**: Easier to update than manual spacing.  
- **GNU Compatibility**: Works in Linux `man`, `groff -T pdf`, and HTML outputs.

---

### **Testing**
```sh
# Check rendering in terminal:
groff -man -T utf8 yourfile.1 | less

# Generate PDF (GNU-only features will work):
groff -man -T pdf yourfile.1 > output.pdf
```

---

### **Summary**
| Macro | Use Case                          | Example                     |
|-------|-----------------------------------|-----------------------------|
| `.TP` | Primary tagged paragraph          | `.TP` + `-v` + description  |
| `.TQ` | Supplemental tag under `.TP`      | `.TQ` + `--verbose=LEVEL`   |

**Rule of Thumb**: Use `.TQ` for **related sub-options** in GNU/Linux man pages. For portable docs, stick to `.TP`.