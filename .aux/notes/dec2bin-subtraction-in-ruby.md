Certainly! Below is a **Ruby program** that converts a **decimal integer to binary** using the **subtraction method from powers of 2**:

### **Ruby Code:**
```ruby
def decimal_to_binary_subtraction(decimal)
return "0" if decimal == 0

# Find the highest power of 2 <= decimal
power = 0
power += 1 while 2 ** (power + 1) <= decimal

binary = ""
remaining = decimal

# Subtract powers of 2 from highest to lowest
while power >= 0
current_power_value = 2 ** power
if remaining >= current_power_value
binary += "1"
remaining -= current_power_value
else
binary += "0"
end
power -= 1
end

binary
end

# Example usage
puts "Enter a decimal number:"
decimal = gets.chomp.to_i
binary = decimal_to_binary_subtraction(decimal)
puts "#{decimal} in binary is #{binary}"
```

### **How It Works:**
1. **Finds the highest power of 2** ≤ the input number.
2. **Subtracts powers of 2** from the number while building the binary string.
3. **Appends '1'** if subtraction is possible, **'0'** otherwise.
4. **Repeats** until all powers down to \(2^0\) are checked.

### **Example Output:**
```
Enter a decimal number:
45
45 in binary is 101101
```

### **Alternative (More Ruby-like Version):**
If you prefer a more concise Ruby-style approach:
```ruby
def decimal_to_binary_subtraction(decimal)
return "0" if decimal == 0

max_power = Math.log2(decimal).to_i
(max_power.downto(0)).each_with_object("") do |power, binary|
binary << (decimal >= 2 ** power ? (decimal -= 2 ** power; "1") : "0")
end
end
```

Would you like any modifications or additional explanations? 😊```ruby name=decimal_to_binary.rb
# This script converts a decimal number to binary representation
# using the method of repeatedly subtracting powers of two.

def decimal_to_binary( decimal )
# Step 1: Input validation
unless decimal.is_a?( Integer ) && decimal >= 0
raise ArgumentError, "Input must be a non-negative integer."
end

# Step 2: Initialize binary representation as an empty string
binary = ""

# Step 3: Determine the highest power of 2 less than or equal to the decimal number
# We start with the largest power of 2 that fits into the decimal number.
highest_power = 0
while 2**highest_power <= decimal
highest_power += 1
end
highest_power -= 1 # Adjust since the loop overshoots by one step

# Step 4: Iteratively subtract powers of 2 and build the binary representation
(highest_power).downto(0) do |current_power|
power_of_two = 2**current_power

if decimal >= power_of_two
binary << "1" # Add '1' to binary result if we can subtract this power of two
decimal -= power_of_two # Subtract the power of two from the decimal value
else
binary << "0" # Add '0' to binary result if this power of two cannot be subtracted
end
end

# Step 5: Return the binary representation
binary
end

# Example usage:
if __FILE__ == $0
# You can test the function by providing input directly
# Example: Convert 13 to binary
decimal_number = 13
puts "Decimal: #{decimal_number}"
puts "Binary: #{decimal_to_binary( decimal_number )}"

# Additional examples
puts "Decimal: 0 -> Binary: #{decimal_to_binary( 0 )}"
puts "Decimal: 255 -> Binary: #{decimal_to_binary( 255 )}"
end
```

### Instructions to execute:
1. Save the script as `decimal_to_binary.rb`.
2. Run the script using `ruby(1)`:
```bash
ruby decimal_to_binary.rb
```
3. Modify the `decimal_number` variable in the example usage section to test different decimal values.

### Key Notes:
- The method uses powers of two to determine binary digits.
- The loop iterates from the highest relevant power of two down to zero, checking each bit position.
- The binary result is built iteratively, one bit at a time.