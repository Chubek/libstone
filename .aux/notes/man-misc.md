Here’s a **comprehensive breakdown** of all **features**, **macros**, **registers**, **strings**, and **special behaviors** of the **Groff `-man`** macro package, as extracted from the document:

---

## **1. Document Structure Macros**  
| Macro | Description |
|-------|-------------|
| `.TH [title] [section] [footer]` | **Title Heading** – Sets man page title, section, and footer. Required first macro. |
| `.SH [heading]` | **Section Heading** – Bold, larger text. Mandatory for sections like `NAME`, `SYNOPSIS`. |
| `.SS [subheading]` | **Subsection Heading** – Indented under `.SH`. Optional for finer structure. |
| `.RS [indent]` | **Relative Start** – Indents block right (default: `5n`). Nestable. |
| `.RE [level]` | **Relative End** – Ends indentation (default: decreases by `1` level). |
| `.EX` / `.EE` | **Example Block** – Monospace, no fill. Used for code/command examples. |
| `.SY` / `.YS` | **Synopsis Block** – Bold command name, indented continuation lines. |

---

## **2. Paragraphing Macros**  
| Macro | Description |
|-------|-------------|
| `.PP` / `.P` / `.LP` | **New Paragraph** – No indentation (synonyms). |
| `.IP [tag] [indent]` | **Indented Paragraph** – Tag at left margin, body indented (`5n` default). |
| `.TP [indent]` | **Tagged Paragraph** – Hanging indent (used for option lists). |
| `.TQ` | **Tag Continuation** – Extra tag for `.TP` (GNU extension). |

---

## **3. Font Style Macros**  
| Macro | Description |
|-------|-------------|
| `.B [text]` | **Bold** – Sets text in bold. |
| `.I [text]` | **Italic** – Sets text in italic (underscored on terminals). |
| `.SM [text]` | **Small** – Reduces font size by 1pt. |
| `.SB [text]` | **Small Bold** – Small + bold. |
| `.BI [a] [b] ...` | **Bold+Italic Alternating** – Args alternate styles. |
| `.BR [a] [b] ...` | **Bold+Roman Alternating** |  
| `.IB [a] [b] ...` | **Italic+Bold Alternating** |  
| `.IR [a] [b] ...` | **Italic+Roman Alternating** |  
| `.RB [a] [b] ...` | **Roman+Bold Alternating** |  
| `.RI [a] [b] ...` | **Roman+Italic Alternating** |  

---

## **4. Hyperlink Macros (GNU Extensions)**  
| Macro | Description |
|-------|-------------|
| `.MR [page] [section] [trail]` | **Man Page Reference** – Formats as `page(section)`. |
| `.MT [email] [trail]` / `.ME` | **Mailto Link** – Wraps text in `mailto:` URI. |
| `.UR [URL] [trail]` / `.UE` | **Web Link** – Wraps text in hyperlink (renders as `<URL>` if unsupported). |

---

## **5. Deprecated Macros**  
| Macro | Description |
|-------|-------------|
| `.DT` | Reset tabs (legacy, avoid). |
| `.HP [indent]` | Hanging paragraph (replaced by `.IP`/`.TP`). |
| `.OP [opt] [arg]` | Formats `[-opt arg]` (limited flexibility). |
| `.PD [space]` | Sets paragraph spacing (use `.PP` instead). |
| `.AT [version]` | AT&T legacy footer (e.g., `System V`). |
| `.BT [version]` | BSD legacy footer (e.g., `4.3BSD`). |

---

## **6. Internal Macros (Hooks)**  
| Macro | Description |
|-------|-------------|
| `.PT` | **Page Header Hook** – Customize headers (rarely used). |
| `.BT` | **Page Footer Hook** – Customize footers (rarely used). |

---

## **7. Special Behaviors**  
- **Input Traps**: `.B`, `.I`, `.SM`, `.SH`, etc., can read the **next line** if no argument is given.  
- **Hyperlinks**: Enabled by default in HTML/PDF (`H=1`), disabled in terminals unless OSC 8 supported.  
- **Capitalization**: Registers `F` (sections) and `M` (title) force uppercase in headers.  
- **Continuous Rendering**: `C=1` disables pagination (default for terminals/HTML).  

---

## **8. Portability Notes**  
- **GNU Extensions**: `.MR`, `.UR`, `.TQ`, `.SY`/`.YS` may not work on AT&T, Solaris, or Plan 9.  
- **Legacy Systems**: Avoid deprecated macros (`.DT`, `.HP`, `.OP`) for modern docs.  
- **Font Limitations**: Only **bold**, *italic*, and roman are guaranteed on all systems.  

---

### **Full Example**  
```groff
.TH GROFF_MAN 7 "2024-03-15" "Groff Manual"
.SH NAME
groff_man \- GNU roff macros for man pages
.SH SYNOPSIS
.B groff
.B \-man
.I file
.RB [ \-T
.IR device ]
.SH DESCRIPTION
.PP
This manual describes the
.B \-man
macro package...
.IP "\fB\-T\fR \fIdevice\fR" 5
Set output device (e.g.,
.BR ps ,
.BR pdf ).
.TP
.B \-H
Disable hyperlinks (set
.I H=0
register).
.UR https://www.gnu.org
GNU Project
.UE
```

Would you like a deeper dive into any specific feature?