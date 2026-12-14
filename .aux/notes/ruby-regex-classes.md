In Ruby, two primary classes deal with regular expressions: **`Regexp`** and **`MatchData`**. They play distinct but closely related roles in working with patterns and matching text.

---

### **1. Regexp Class**

The `Regexp` class represents a regular expression, which is a pattern used to match strings. It provides methods and syntax for pattern matching, substitution, and text manipulation.

#### **Basic Usage**
A `Regexp` object can be created using:
- **Literal syntax**: `/pattern/`
- **Constructor**: `Regexp.new('pattern')`

Example:
```ruby
pattern = /hello/
pattern.match("hello world")  # Matches "hello"
```

#### **Key Methods**
1. **`match`**: Matches the regular expression with a string and returns a `MatchData` object if there's a match; otherwise, returns `nil`.
   ```ruby
   /abc/.match("abcdef")  # => #<MatchData "abc">
   ```
   
2. **`=~`**: Checks if the string matches the pattern and returns the starting index of the match (or `nil` if no match).
   ```ruby
   /abc/ =~ "abcdef"  # => 0
   ```

3. **`===`**: Used in case statements for matching.
   ```ruby
   case "hello"
   when /ell/
     puts "Matched!"
   end
   ```

4. **`scan`**: Finds all occurrences of the pattern in the string.
   ```ruby
   "hello world".scan(/l/)  # => ["l", "l", "l"]
   ```

5. **`sub` and `gsub`**: Substitutes the first match (`sub`) or all matches (`gsub`) with a replacement.
   ```ruby
   "hello world".sub(/l/, 'X')   # => "heXlo world"
   "hello world".gsub(/l/, 'X') # => "heXXo worXd"
   ```

6. **Flags and Modifiers**:
   - `/pattern/i`: Case-insensitive matching.
   - `/pattern/m`: Multiline mode.
   - `/pattern/x`: Ignore whitespace in the pattern.

#### **Examples**
```ruby
pattern = /ruby/i
puts pattern.match("I love Ruby!")  # Case-insensitive match
```

---

### **2. MatchData Class**

The `MatchData` class represents the results of a match operation performed by a `Regexp`. It provides detailed information about the match, including matched strings and capture groups.

#### **Basic Usage**
A `MatchData` object is returned when a regular expression successfully matches a string.

Example:
```ruby
match = /(\d+)-(\d+)/.match("123-456")
```

#### **Key Methods**
1. **`[index]`**: Access matched strings or capture groups by index.
   ```ruby
   match[0]  # => "123-456" (entire match)
   match[1]  # => "123" (first group)
   match[2]  # => "456" (second group)
   ```

2. **`captures`**: Returns all capture groups as an array.
   ```ruby
   match.captures  # => ["123", "456"]
   ```

3. **`pre_match` and `post_match`**: Returns the string before and after the match.
   ```ruby
   match.pre_match  # => ""
   match.post_match # => ""
   ```

4. **`length` or `size`**: Returns the number of capture groups.
   ```ruby
   match.length  # => 3 (includes the entire match and 2 groups)
   ```

5. **`to_a`**: Converts the match data into an array.
   ```ruby
   match.to_a  # => ["123-456", "123", "456"]
   ```

#### **Examples**
```ruby
pattern = /(\d+)-(\d+)/
match = pattern.match("123-456")
puts match[0]       # Entire match: "123-456"
puts match.captures # Capture groups: ["123", "456"]
```

---

### **Differences Between `Regexp` and `MatchData`**

| **Feature**        | **Regexp**                                   | **MatchData**                                |
|---------------------|----------------------------------------------|----------------------------------------------|
| **Purpose**         | Represents a regular expression pattern.    | Represents the results of a successful match.|
| **Usage**           | Defines and manipulates regex patterns.      | Provides details about matched strings.      |
| **Return Type**     | Returns `MatchData` or `nil` on matching.    | Returns matched strings, groups, and metadata.|
| **Methods**         | Operates on patterns (`match`, `scan`, etc.).| Operates on match results (`captures`, etc.).|

---

### **3. Related Classes and Concepts**

#### **String Methods with Regular Expressions**
The `String` class integrates well with regular expressions. Many `String` methods accept regular expressions as arguments, such as:
- `String#match`
- `String#scan`
- `String#sub` and `String#gsub`
- `String#split`

Example:
```ruby
"hello world".split(/o/)  # => ["hell", " w", "rld"]
```

#### **Using Regular Expressions with Case Statements**
Regular expressions can be used with `case` statements for pattern matching:
```ruby
case "hello"
when /ell/
  puts "Matched!"
end
```

---

### **4. Practical Applications**

#### **Validation**
Regular expressions are commonly used for validating input.
```ruby
email = "user@example.com"
if /^[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,}$/i.match(email)
  puts "Valid email"
else
  puts "Invalid email"
end
```

#### **Pattern Matching**
Extracting information from text using capture groups:
```ruby
text = "Date: 2025-06-14"
match = /(\d{4})-(\d{2})-(\d{2})/.match(text)
puts "Year: #{match[1]}, Month: #{match[2]}, Day: #{match[3]}"
```

#### **Text Manipulation**
Replacing text with `sub` or `gsub`:
```ruby
puts "hello world".gsub(/l/, '*')  # => "he**o wor*d"
```

---

### **Conclusion**
- `Regexp` is used to define and work with patterns.
- `MatchData` is used to retrieve detailed information from a match.
- They complement each other, with `Regexp` performing the match and `MatchData` providing results.
- Together, they are powerful tools for text processing, validation, and manipulation in Ruby.

Let me know if you’d like examples tailored to specific use cases!