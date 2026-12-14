### **Groff `-man` Font Style Macros**  
Font style macros in `-man` let you apply **bold**, *italic*, and other text formatting. They fall into two categories:  
1. **Single-style macros** (e.g., `.B` for bold).  
2. **Alternating-style macros** (e.g., `.BI` for bold/italic alternation).  

---

## **1. Single-Style Macros**  
| Macro   | Effect               | Example                     | Output            |  
|---------|----------------------|-----------------------------|-------------------|  
| `.B`    | **Bold**             | `.B text`                   | **text**          |  
| `.I`    | *Italic*             | `.I text`                   | *text*            |  
| `.SM`   | Small (1pt smaller)  | `.SM text`                  | <small>text</small> |  
| `.SB`   | Small + **Bold**     | `.SB text`                  | <small>**text**</small> |  

**Key Notes**:  
- **Terminal Rendering**:  
- *Italic* may show as `_underscores_` on some terminals.  
- `SM`/`SB` only visibly differ on typesetting devices (e.g., PDF).  
- **Input Traps**: If no argument is given, the **next line** becomes the formatted text:  
```groff
.B
This becomes bold.
```

---

## **2. Alternating-Style Macros**  
These apply **different styles to alternating arguments** (no spaces between args):  

| Macro   | Pattern              | Example                           | Output               |  
|---------|----------------------|-----------------------------------|----------------------|  
| `.BI`   | **Bold** *Italic*    | `.BI "flag" "value"`              | **flag***value*      |  
| `.BR`   | **Bold** Roman       | `.BR "cmd" "(1)"`                 | **cmd**(1)           |  
| `.IB`   | *Italic* **Bold**    | `.IB "var" "=1"`                  | *var***=1**          |  
| `.IR`   | *Italic* Roman       | `.IR "user@host"`                 | *user@host*          |  
| `.RB`   | Roman **Bold**       | `.RB "[" "--verbose" "]"`         | [**--verbose**]      |  
| `.RI`   | Roman *Italic*       | `.RI "See " "man(1)"`             | See *man(1)*         |  

**Rules**:  
1. **Quotes Required**: Arguments with spaces must be quoted:  
```groff
.BI "long flag" " value"  # Correct: **long flag***value*
```  
2. **No Input Traps**: Must provide arguments (unlike single-style macros).  

---

## **3. Special Cases**  
### **Escaping in Alternating Macros**  
Use `\&` to prevent Groff from misparsing punctuation:  
```groff
.IR "filename\&.txt"  # Renders as *filename.txt* (not a macro call).
```

### **Hyphenation Control**  
- **Non-breaking hyphen**: `\-` (e.g., `non\-breaking`).  
- **Soft hyphen**: `\%` (breakable, e.g., `hy\%phen\%ate`).  

---

## **4. Portability Notes**  
- **GNU Extensions**: `.SB`, alternating macros (`.BI`, `.BR`, etc.) may not work in classic AT&T `man`.  
- **`mandoc` (BSD/macOS)**: Supports single-style macros (`.B`, `.I`) but may ignore `.SM`/`.SB`.  

---

## **5. Examples**  
### **Command Synopsis (`.SH SYNOPSIS`)**  
```groff
.SY \fBcommand\fP
.BI \-f " FILE"
.RB [ \-\-verbose ]
.YS
```  
**Renders as**:  
```
command -f FILE [--verbose]
```

### **Option Descriptions (`.SH OPTIONS`)**  
```groff
.TP
.BI \-o " FILE"
Output file. Use
.I stdin
if omitted.
.TP
.B \-\-debug
Enable *debug* mode (alias:
.BR \-d ).
```  
**Renders as**:  
```
-o FILE  Output file. Use stdin if omitted.
--debug  Enable debug mode (alias: -d).
```

---

## **6. Summary Table**  
| Macro Type       | Example                 | Use Case                          |  
|------------------|-------------------------|-----------------------------------|  
| **Single-style** | `.B text`               | Bold flags (`-v`), command names. |  
| **Alternating**  | `.BR cmd (1)`           | Mixed formatting (e.g., `cmd(1)`).|  
| **Small text**   | `.SB WARNING`           | Footnotes, warnings.              |  

---

## **7. Pro Tips**  
1. **For Flags**: Always use `\-` (non-breaking):  
```groff
.B \-v  # Correct: **-v**
```  
2. **For Code**: Use `.EX`/`.EE` blocks (monospace).  
3. **Test Rendering**:  
```sh
groff -man -T utf8 file.1 | less
```  

---

### **Final Advice**  
- Use **`.B`/`.I`** for simplicity.  
- Use **alternating macros** (`.BR`, `.IR`) for compact formatting.  
- **Escape special chars**: `\&.`, `\-`, `\"`.  

Need a **cross-reference** or **hyperlink** example? Ask!