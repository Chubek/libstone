Converting a decimal integer to binary using the **subtraction method from powers of 2** is an alternative approach to the standard division-by-2 method. Here's how it works:

### **Steps to Convert Decimal to Binary Using Subtraction:**
1. **Find the highest power of 2 ≤ the decimal number.**
   - Start with the largest power of 2 that is less than or equal to the given decimal number.

2. **Subtract this power of 2 from the decimal number.**
   - Record a **1** in the corresponding binary digit (bit) position.

3. **Move to the next lower power of 2 and repeat.**
   - If the remaining value is ≥ the current power of 2, subtract it and place a **1** in that bit position.
   - If not, place a **0** and proceed to the next lower power.

4. **Continue until you reach \(2^0 = 1\).**
   - The binary number is formed by the sequence of 1s and 0s from left to right (highest power to lowest).

---

### **Example: Convert \(45_{10}\) to Binary**
1. **List powers of 2 ≤ 45:**
   \[
   2^5 = 32, \quad 2^4 = 16, \quad 2^3 = 8, \quad 2^2 = 4, \quad 2^1 = 2, \quad 2^0 = 1
   \]
   
2. **Perform subtraction and track binary digits:**
   - \(45 - 32 = 13\) → **1** (for \(2^5\))
   - \(13 < 16\) → **0** (for \(2^4\))
   - \(13 - 8 = 5\) → **1** (for \(2^3\))
   - \(5 - 4 = 1\) → **1** (for \(2^2\))
   - \(1 < 2\) → **0** (for \(2^1\))
   - \(1 - 1 = 0\) → **1** (for \(2^0\))

3. **Write the binary digits in order:**
   \[
   45_{10} = \mathbf{1}\ (32) + \mathbf{0}\ (16) + \mathbf{1}\ (8) + \mathbf{1}\ (4) + \mathbf{0}\ (2) + \mathbf{1}\ (1)
   \]
   \[
   45_{10} = \mathbf{101101}_2
   \]

---

### **Advantages & Disadvantages:**
✔ **Intuitive for small numbers** (helps visualize bit positions).  
❌ **Less efficient for large numbers** compared to division-by-2 method.  

Would you like another example? 😊