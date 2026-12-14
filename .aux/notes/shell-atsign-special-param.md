Here are some practical examples demonstrating how `@` (positional parameters) behaves in different contexts, based on the rules summarized earlier:

---

### **1. Basic Expansion (No Quotes)**
```sh
set -- "one two" "three" "" "four"
echo $@
```
**Output**:  
```
one two three four
```
**Explanation**:  
- `$@` expands to `"one two" "three" "" "four"`.  
- Without quotes, empty fields (`""`) are dropped, and fields are split by `IFS` (default: spaces).  
- `"one two"` remains intact because it was a single argument, but if `IFS` were set differently, splitting could change.

---

### **2. Double-Quoted Expansion (Fields Preserved)**
```sh
set -- "one two" "three" "" "four"
echo "$@"
```
**Output**:  
```
one two three  four
```
**Explanation**:  
- `"$@"` keeps each positional parameter as a separate field.  
- The empty field (`""`) is preserved as a gap between `three` and `four`.  
- This is the **safe** way to iterate arguments without unintended splitting.

---

### **3. Field Splitting with Custom `IFS`**
```sh
set -- "a:b" ":c" "d:"
IFS=":"
echo $@
```
**Output**:  
```
a b  c d
```
**Explanation**:  
- `IFS=":"` splits fields at colons.  
- `"a:b"` splits into `a` and `b`.  
- `":c"` splits into an empty field (dropped) and `c`.  
- `"d:"` splits into `d` and an empty field (dropped).

---

### **4. Edge Case: No Positional Parameters**
```sh
set --  # No arguments
echo "$@"
```
**Output**:  
*(Nothing, zero fields)*  
**Explanation**:  
- `$@` expands to nothing, even in double-quotes.  

But if mixed with other expansions:  
```sh
set --
echo "before${@}after"
```
**Output**:  
```
beforeafter
```
**Unspecified Behavior**:  
- Some shells may treat `${@}` inside a word as **one empty field**, others as **zero fields**.  

---

### **5. Embedded in `${param:-word}`**
```sh
unset param
set -- "x y" "z"
echo "${param:-$@}"
```
**Output**:  
```
x y z
```
**Explanation**:  
- Since `${param:-word}` would split if `param` were used, `$@` inside it retains separate fields.  
- Equivalent to `echo "x y" "z"`.  

---

### **Key Lessons**:  
- **Always use `"$@"`** to preserve argument boundaries (e.g., in scripts).  
- Unquoted `$@` is dangerous—subject to `IFS` splitting and empty-field removal.  
- Edge cases (empty params, embedded expansions) can lead to shell-specific behavior.  

Would you like a deeper dive into a specific scenario?