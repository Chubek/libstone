Here is a Ruby implementation for converting a decimal number to a 2's-complement binary representation.

```ruby name=decimal_to_twos_complement.rb
def decimal_to_twos_complement( number, bits )
  raise ArgumentError, "Bits must be greater than 0" unless bits > 0
  
  max_positive = ( 1 << ( bits - 1 ) ) - 1
  min_negative = -( 1 << ( bits - 1 ) )

  raise ArgumentError, "Number out of range for #{bits}-bit representation" if number > max_positive || number < min_negative

  if number >= 0
    number.to_s( 2 ).rjust( bits, '0' ) # Zero-pad positive numbers
  else
    # For negative numbers, apply 2's complement calculation
( ( 1 << bits ) + number ).to_s( 2 )
end
end

# Example Usage
puts decimal_to_twos_complement( 5, 8 )  # => "00000101"
puts decimal_to_twos_complement( -5, 8 ) # => "11111011"
puts decimal_to_twos_complement( 127, 8 ) # => "01111111"
puts decimal_to_twos_complement( -128, 8 ) # => "10000000"
```

### Explanation:
1. **Positive Numbers**:
- Simply convert the number to binary using `to_s( 2 )` and pad with leading zeros using `rjust`.

2. **Negative Numbers**:
- Compute the 2's complement by adding the negative number to \( 2^{\text{bits}} \), then convert to binary.

3. **Range Validation**:
   - `bits` determines the range of numbers that can be represented. For \( n \)-bits, the range is:
     - Positive: \( 0 \) to \( 2^{n-1} - 1 \)
     - Negative: \( -2^{n-1} \) to \( -1 \)

### How to Execute:
1. Save the code into a file named `decimal_to_twos_complement.rb`.
2. Run the script using:
   ```bash
   ruby decimal_to_twos_complement.rb
   ```
3. Modify the `puts` statements or call the function with custom arguments to test various inputs.

### Notes:
- Ensure `bits` is sufficient to represent the number; otherwise, it raises an `ArgumentError`.
- The example uses common cases like \( 8 \)-bit representation. Adjust `bits` for other widths.