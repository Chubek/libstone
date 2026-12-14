Here’s a **Markdown table** summarizing the **registers (numeric)** and **strings** used in **Groff’s `-man`** macro package:  

---

### **Registers (Numeric Variables)**  
| Register | Default Value | Description |
|----------|---------------|-------------|
| `P`      | `1`           | Page number (resets to `1` unless `C` is set). |
| `S`      | `10`, `11`, or `12` | Base font size (in points). |
| `LL`     | `78n` (terminal), `6.5i` (typesetting) | Line length. |
| `LT`     | Same as `LL`  | Title line length. |
| `PD`     | `0.4v` (typesetting), `1v` (terminal) | Paragraph spacing. |
| `PI`     | `5n`          | Paragraph indentation (for `.IP`/`.TP`). |
| `PO`     | `7.2n` (typesetting), `7n` (terminal) | Page offset (left margin). |
| `PS`     | `10` (default) | Point size for body text. |
| `VS`     | `12`          | Vertical spacing (baseline distance). |
| `HY`     | `1` (enabled) | Hyphenation (`0` = disable). |
| `C`      | `0` (disabled) | Continuous rendering mode (`1` = enabled). |
| `A`      | `b` (both margins) | Text adjustment (`l` = left-aligned). |
| `F`      | `0` (disabled) | Capitalize section headings (`1` = enabled). |
| `M`      | `0` (disabled) | Capitalize man page title (`1` = enabled). |
| `D`      | `0` (disabled) | Double-sided layout (`1` = enabled). |
| `H`      | `1` (enabled) | Hyperlinks (`0` = disable). |

---

### **Strings (Predefined Text Macros)**  
| String | Example Output | Description |
|--------|----------------|-------------|
| `\*R`  | `®` (or `(Reg.)`) | Registered sign. |
| `\*S`  | Resets font size | Default type size reset. |
| `\*(lq` | `“` | Left double-quote. |
| `\*(rq` | `”` | Right double-quote. |
| `\*T`  | `™` (or `(TM)`) | Trademark symbol. |
| `\*F`  | (Font family) | Font for section headings (default: bold). |
| `\*M`  | (Font family) | Font for man page titles (default: italic). |

---

### **Notes:**
- **Registers** can be modified via `.nr` (e.g., `.nr PS 12`).  
- **Strings** are interpolated with `\*` (e.g., `\*(lq` for `“`).  
- **Hyperlinks** (`H` register) depend on terminal support (OSC 8).  
- **Deprecated features** (e.g., `.DT`, `.PD`) exist for legacy compatibility.  

Would you like additional details on any specific register or string?