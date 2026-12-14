Here’s a **commented boilerplate** for a **command-line utility** (section **1**) using Groff’s `-man` macros, with explanations for each part:

---

```groff
.\" ===== HEADER (Required) =====
.TH "COMMAND" 1 "YYYY-MM-DD" "Version" "Section Title"
.\" .TH [name] [section] [date] [version] [manual title]
.\" - `COMMAND`: Name of the utility (uppercase in output).
.\" - `1`: Section number (1 for user commands).
.\" - `YYYY-MM-DD`: Last modified date (ISO format preferred).
.\" - `Version`: Tool version (e.g., "1.0.0").
.\" - `Section Title`: Manual category (e.g., "General Commands").

.\" ===== NAME SECTION (Mandatory) =====
.SH NAME
command \- one-line description of the utility
.\" .SH NAME must be the first section.
.\" Format: `command \- description` (hyphen is escaped as `\-`).

.\" ===== SYNOPSIS (Mandatory) =====
.SH SYNOPSIS
.B command
[\fIOPTION\fP]... \fIARG1\fP [\fIARG2\fP]...
.\" .B: Bold for command name.
.\" \fI...\fP: Italics for placeholders.
.\" [...] Optional arguments, `...` for repeatable.
.\" Example: `grep -r "pattern" /path`

.\" ===== DESCRIPTION =====
.SH DESCRIPTION
.PP
Longer explanation of the utility's purpose and behavior.
Use
.B bold
for flags (\-f) and
.I italics
for arguments (e.g., \fIFILE\fP).
.\" .PP: Start a new paragraph.
.\" \fB/\fI: Font changes mid-text.

.\" ===== OPTIONS =====
.SH OPTIONS
.TP
.BR \-f ", " \-\-file =\fIFILE\fP
Description of this option. Use \fB\-f\fP for short flags,
\fB\-\-flag\fP for long ones, and \fIitalic\fP for arguments.
.TP
.B \-v
Enable verbose mode. Repeatable options use \fB...\fP.
.\" .TP: Tagged paragraph (hanging indent).
.\" .BR: Bold + Roman alternating (for "-f, --file").

.\" ===== EXAMPLES =====
.SH EXAMPLES
.PP
.B command \-f input.txt
.RS
.PP
Example description. Use \fB.EX/.EE\fP for code blocks.
.RE
.\" .RS/.RE: Indent example block.

.\" ===== EXIT STATUS =====
.SH EXIT STATUS
.PP
0 on success, 1 on error.
.\" Standard for CLI tools.

.\" ===== SEE ALSO =====
.SH SEE ALSO
.BR grep (1),
.BR awk (1),
.UR https://example.com
Online docs
.UE
.\" .BR: Bold + Roman for cross-references.
.\" .UR/.UE: Hyperlinks (GNU extension).

.\" ===== AUTHOR =====
.SH AUTHOR
Your Name <your@email.com>
.\" Optional but recommended.
```

---

### **Key Annotations**:
1. **`.TH`**  
   - Must be the **first line**.  
   - Fields are **space-separated** (use quotes if values contain spaces).  

2. **`.SH NAME`**  
   - **Mandatory format**: `command \- description`.  
   - The `\-` **must be escaped** (`\-`).  

3. **`.SH SYNOPSIS`**  
   - Use `\fB` (bold) for **command/flags**, `\fI` (italic) for **placeholders**.  
   - `[...]` = optional, `...` = repeatable.  

4. **`.SH OPTIONS`**  
   - **Best practice**: Use `.TP` for consistent indentation.  
   - `.BR` alternates bold/roman (e.g., `-f, --file`).  

5. **Escaping Special Chars**  
   - `\-` for hyphens, `\fB`/`\fI` for fonts, `\&.` for leading dots.  

6. **Portability**  
   - Avoid GNU extensions (`.UR`, `.TP`) if targeting **non-GNU systems**.  

---

### **Example Rendered Output**:
```
NAME
    command - one-line description

SYNOPSIS
    command [OPTION]... ARG1 [ARG2]...

OPTIONS
    -f, --file=FILE
        Description of this option.
    -v  Enable verbose mode.
```

---

### **Pro Tips**:
- Test with:  
  ```sh
  groff -man -T utf8 file.1 | less
  ```
- For **PDF output**:  
  ```sh
  groff -man -T pdf file.1 > file.pdf
  ```

Would you like a version with **deprecated macros** for legacy systems?