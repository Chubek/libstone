Here’s a **commented boilerplate** for a **library function** (custom section **3boilerplate**) using Groff’s `-man` macros, tailored for APIs while maintaining UNIX manpage conventions:

---

```groff
.\" ===== HEADER (Custom Section) =====
.TH "LIBRARY_FUNCTION" 3boilerplate "YYYY-MM-DD" "Library Name" "API Reference"
.\" .TH [name] [section] [date] [library] [manual title]
.\" - `3boilerplate`: Custom section (e.g., 3malloc, 3socket).
.\" - "Library Name": Parent library (e.g., "libc", "OpenSSL").

.\" ===== NAME (Mandatory) =====
.SH NAME
library_function \- one-line description of the function's purpose
.\" Format: `function_name \- description` (escape hyphen).

.\" ===== SYNOPSIS (Header/Includes) =====
.SH SYNOPSIS
.nf
.\" .nf/.fi: Disable filling for code blocks.
#include <library_header.h>
.\" Header file (use angle brackets for system libs).

.BI "ret_type library_function(" "type1 arg1" ", " "type2 arg2" ");"
.\" .BI: Bold-Italic alternating for function prototype.
.\" Split args with commas/quotes for proper spacing.
.fi

.\" ===== DESCRIPTION =====
.SH DESCRIPTION
.PP
Detailed explanation of the function's behavior, including:
.IP \(bu 3
Parameter meanings (use \fIarg1\fP for italics).
.IP \(bu 3
Thread-safety/error handling notes.
.IP \(bu 3
Side effects (e.g., "allocates memory").
.\" \(bu: Bullet point (escape special char).

.\" ===== PARAMETERS =====
.SH PARAMETERS
.TP
.I arg1
Description of first parameter (type: \fBtype1\fP).
.TP
.I arg2
Description of second parameter (type: \fBtype2\fP).
.\" .TP: Tagged paragraph for parameter docs.

.\" ===== RETURN VALUE =====
.SH RETURN VALUE
.PP
.B ret_type
.RS
.PP
Description of return value. On error, returns:
.RS
.TP
.B NULL
If memory allocation fails.
.TP
.B \-1
If invalid arguments are provided.
.RE
.RE
.\" Nested .RS/.RE for complex return docs.

.\" ===== EXAMPLES =====
.SH EXAMPLES
.nf
.\" Code block example
#include <library_header.h>

int result = library_function(42, "example");
if (result == \-1) {
perror("library_function failed");
}
.fi

.\" ===== ERRORS =====
.SH ERRORS
.TP
.B EINVAL
.I arg2
is NULL.
.TP
.B ENOMEM
Insufficient memory.
.\" Use errno macros (bold) + descriptions (italics).

.\" ===== SEE ALSO =====
.SH SEE ALSO
.BR related_function (3boilerplate),
.BR pthreads (7),
.UR https://docs.example.com
Official API Docs
.UE
```

---

### **Key Differences from CLI Boilerplate**:
1. **Section Number**  
- Use `3custom` (e.g., `3boilerplate`, `3malloc`) for libraries.  
- Convention: `3` = libraries, `2` = system calls, `1` = commands.

2. **SYNOPSIS**  
- Show `#include` directives and function prototype.  
- `.BI` for **bold-italic alternating** args (ensures proper spacing).

3. **Parameters/Return Values**  
- Document each arg with `.TP` (tagged paragraph).  
- Use nested `.RS/.RE` for complex return conditions.

4. **Errors**  
- List `errno` codes (e.g., `EINVAL`) in **bold**, descriptions in *italics*.

5. **Examples**  
- Wrap code in `.nf`/`.fi` (no-fill) to preserve formatting.

---

### **Rendered Output Preview**:
```
NAME
library_function − one-line description

SYNOPSIS
#include <library_header.h>
ret_type library_function(type1 arg1, type2 arg2);

PARAMETERS
arg1  Description of first parameter (type: type1).
arg2  Description of second parameter (type: type2).

RETURN VALUE
ret_type
Description. On error, returns:
NULL   If memory allocation fails.
-1     If invalid arguments are provided.
```

---

### **Pro Tips**:
- **Testing**:  
```sh
groff -man -T utf8 libfunc.3boilerplate | less
```
- **PDF Output**:  
```sh
groff -man -T pdf libfunc.3boilerplate > libfunc.pdf
```
- **Portability**: Replace GNU extensions (`.UR`, `.BI`) with raw `.B`/`.I` if needed.

Need adjustments for a **specific library convention** (e.g., POSIX, Win32)?