To mimic GNU `-man` extensions (like `.MR`, `.UR`, `.TQ`, etc.) in a **portable** way that works on BSD/macOS (`mandoc`) and classic Unix systems, use these alternatives:

---

### **1. Cross-References (Replace `.MR`)**
#### **GNU (Non-Portable)**
```groff
.MR m4 1 ,
.MR groff 7
```
#### **Portable Alternative**
```groff
.BR m4 (1),
.BR groff (7)
```
**Renders as**:  
`m4(1), groff(7)`  
**Notes**:  
- `.BR` alternates bold/roman (no hyperlinks, but works everywhere).  
- For **descriptions**, use `.TP`:  
```groff
.TP
.BR m4 (1)
Macro processor.
```

---

### **2. Hyperlinks (Replace `.UR`/`.UE`)**
#### **GNU (Non-Portable)**
```groff
.UR https://example.com
Click here
.UE
```
#### **Portable Alternative**
```groff
.B https://example.com
```
**Renders as**:  
`https://example.com` (no hyperlink, but visible).  
**For email**:  
```groff
.B <user@example.com>
```

---

### **3. Tagged Paragraph Continuation (Replace `.TQ`)**
#### **GNU (Non-Portable)**
```groff
.TP
.B \-v
Verbose mode.
.TQ
.B \-\-verbose
Alias for \-v.
```
#### **Portable Alternative**
```groff
.TP
.B \-v
Verbose mode.
.TP
.B \-\-verbose
Alias for \-v.
```
**Renders as**:  
```
-v          Verbose mode.
--verbose  Alias for -v.
```
**Trade-off**: Less compact, but universally supported.

---

### **4. Synopsis Block (Replace `.SY`/`.YS`)**
#### **GNU (Non-Portable)**
```groff
.SY command
.B \-flag
.I arg
.YS
```
#### **Portable Alternative**
```groff
.B command
.RB [ \-flag
.IR arg ]
```
**Renders as**:  
`command [-flag arg]`  
**For multi-line**:  
```groff
.B command
.RB [ \-flag1 ]
.br
.RB [ \-flag2
.IR arg ]
```

---

### **5. Font Styles (Replace GNU-Only Macros)**
#### **Small Bold (`.SB`) → Portable**
```groff
.B \s-1WARNING\s0
```
- `\s-1` reduces size, `\s0` resets.  
- **Renders as**: <small>**WARNING**</small> (size may not change in terminals).  

#### **Alternating Styles (`.BI`, `.BR`, etc.)**  
Already portable (use `.BR`, `.IR`, etc.).

---

### **6. Deprecated Macros (Avoid)**
| GNU Macro       | Portable Replacement          |  
|-----------------|-------------------------------|  
| `.OP`           | `.RB [ \-flag " " \fIarg\fP ]` |  
| `.HP`           | `.TP` + manual indentation    |  
| `.PD`           | `.PP` (or no spacing)         |  

---

### **7. Conditional Fallbacks (Advanced)**
For docs targeting **both GNU and BSD**, use `.if` to toggle GNU extensions:  
```groff
.if \n(.g \{\
.  MR m4 1 ,
.\}
.if !\n(.g \{\
.  BR m4 (1),
.\}
```
**Explanation**:  
- `\n(.g` = 1 if using GNU groff, 0 otherwise.  
- **Downside**: Doubles maintenance.  

---

### **Full Portable Example**
```groff
.SH NAME
command \- does something
.SH SYNOPSIS
.B command
.RB [ \-v ]
.RB [ \-o
.IR file ]
.SH OPTIONS
.TP
.B \-v
Verbose mode.
.TP
.B \-o
Output file (default:
.I stdout
).
.SH SEE ALSO
.BR m4 (1),
.BR groff (7),
.B https://example.com
```

---

### **Key Takeaways**
1. **Stick to POSIX `-man` macros**:  
- `.B`, `.I`, `.BR`, `.TP`, `.PP`.  
2. **Avoid GNU extensions**:  
- `.MR`, `.UR`, `.TQ`, `.SY`/`.YS`, `.SB`.  
3. **Manual formatting**:  
- Use `.br` for line breaks, `\ ` for alignment.  
4. **Test everywhere**:  
```sh
mandoc -T utf8 file.1 | less    # BSD/macOS
groff -man -T utf8 file.1 | less # Linux
```

This ensures your manpage works **on all Unix-like systems**, from macOS to Alpine Linux (which uses `mandoc`).