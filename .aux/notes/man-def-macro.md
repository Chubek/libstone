### **Extending `-man` with Custom Troff Macros**  
To add your own macros to Groff’s `-man` package, you can:  
1. **Define macros in the document** (local).  
2. **Create a custom macro file** (global).  
3. **Override built-in macros** (advanced).  

Here’s how to do it **portably** and **safely**:

---

## **1. Defining Macros Inline**  
Add macros directly in your man page using `.de` (define):  

### **Example: Custom Highlight Macro**  
```groff
.\" Define a macro for yellow-highlighted text (PDF only)
.de YELLOW
.  ie \\n(.g .pdfroff code "\f[#FFFF00]\\$1\f[]"  \" GNU-only (PDF)
.  el \{\
.    B \\$1  \" Fallback: bold for non-GNU
.  \}
..
```
**Usage**:  
```groff
.YELLOW "Warning: This is experimental."
```
**Effect**:  
- Renders as **yellow text** in PDF (Groff) or **bold** in terminals/BSD.

---

## **2. Custom Macro Files**  
For reusable macros across projects:  

### **Step 1: Create a Macro File**  
Save as `mymacros.tmac`:  
```groff
.\" mymacros.tmac - Custom macros for -man
.de NOTE
.  IP \(bu 4  \" Bullet point
.  B NOTE: 
\\$1
..
```
**Features**:  
- `\(bu` = bullet symbol (•).  
- `\\$1` = First argument.  

### **Step 2: Load in Your Man Page**  
```groff
.if \n(.g .mso mymacros.tmac  \" GNU groff only
.NOTE "This is a portable note macro."
```
**Fallback for BSD**:  
```groff
.if !\n(.g \{\
.  de NOTE
.    IP \\[bu] 4
.    B NOTE: 
\\$1
.  \}
.\}
```

---

## **3. Overriding Built-in Macros**  
Redefine existing macros (e.g., `.SH`):  
```groff
.de SH
.  nr SH-Level +1  \" Track section depth
.  ss 12  \" Letter-spacing
.  B \\$1  \" Force bold
.  PP
..
```
**Caution**:  
- May break man page validation tools.  
- Test with:  
```sh
groff -man -T utf8 yourfile.1 | less
```

---

## **4. Conditional Macros (GNU vs. BSD)**  
Use `.if` to handle differences:  
```groff
.if \n(.g \{\
.  de URL
.    UR \\$1
.    \\$2
.    UE
.  \}
.\}
.if !\n(.g \{\
.  de URL
.    B \\$1
.  \}
.\}
```
**Usage**:  
```groff
.URL "https://example.com" "Click Here"
```

---

## **5. Escaping and Safety**  
- **Prefix macros**: Use `..` (e.g., `..X`) to avoid conflicts.  
- **Reset macros**: Restore defaults after use:  
```groff
.rm NOTE  \" Remove macro
```

---

## **6. Testing**  
```sh
# GNU groff (Linux):
groff -man -T pdf yourfile.1 > out.pdf

# BSD mandoc (macOS/BSD):
mandoc -T pdf yourfile.1 > out.pdf
```

---

## **Example: Full Customization**  
**File `mymacros.tmac`**:  
```groff
.de WARNING
.  IP \\[bu] 4
.  B WARNING: 
\\$1
.  sp 0.5
..
```
**Man Page**:  
```groff
.TH MYAPP 1
.mso mymacros.tmac
.SH NAME
myapp \- does something
.WARNING "This tool overwrites files!"
```
**Renders as**:  
```
• WARNING: This tool overwrites files!
```

---

## **Key Takeaways**  
1. **`.de` + `.if`**: Define macros conditionally.  
2. **Macro files**: Save reusable macros in `.tmac` files.  
3. **Avoid conflicts**: Prefix names (e.g., `..X`).  
4. **Test**: Check on both GNU (`groff`) and BSD (`mandoc`).  

This lets you extend `-man` **without breaking portability**.