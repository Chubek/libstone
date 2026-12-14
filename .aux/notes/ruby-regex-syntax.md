Ruby's regular expression syntax is built on Perl-compatible regular expressions (PCRE), making it very powerful and expressive. Below is a detailed tour of Ruby's regex grammar, including notation and examples.

---

### **Regular Grammar of Ruby's Regex Syntax**

#### **1. Basic Characters**
- **Literal Characters**: Match themselves unless they are special characters.
  Example:
  ```ruby
  /cat/  # Matches "cat"
  ```

#### **2. Metacharacters**
Special characters with specific meanings in regex:
```plaintext
. ^ $ * + ? { } [ ] \ | ( )
```
To match a literal metacharacter, escape it with `\`.

Example:
```ruby
/\./  # Matches a literal dot (.)
```

---

#### **3. Anchors**
Anchors specify positions in the string:
- **`^`**: Matches the beginning of the string.
- **`$`**: Matches the end of the string.

Examples:
```ruby
/^cat/    # Matches "cat" at the start of the string
/cat$/    # Matches "cat" at the end of the string
```

---

#### **4. Character Classes**
Character classes match specific sets of characters:
- **`[abc]`**: Matches any one of `a`, `b`, or `c`.
- **`[^abc]`**: Matches any character except `a`, `b`, or `c`.
- **Ranges**: `[a-z]` matches any lowercase alphabetic character.

Examples:
```ruby
/[aeiou]/  # Matches any vowel
/[^0-9]/   # Matches any non-digit
```

---

#### **5. Predefined Character Classes**
Ruby provides shorthand for common sets of characters:
- **`\d`**: Matches any digit (`[0-9]`).
- **`\D`**: Matches any non-digit.
- **`\w`**: Matches word characters (`[a-zA-Z0-9_]`).
- **`\W`**: Matches non-word characters.
- **`\s`**: Matches whitespace (`[ \t\r\n\f]`).
- **`\S`**: Matches non-whitespace.

Examples:
```ruby
/\d{3}/    # Matches exactly three digits
/\w+/      # Matches one or more word characters
```

---

#### **6. Quantifiers**
Quantifiers specify how many times a pattern can occur:
- **`*`**: Matches 0 or more occurrences.
- **`+`**: Matches 1 or more occurrences.
- **`?`**: Matches 0 or 1 occurrence.
- **`{n}`**: Matches exactly `n` occurrences.
- **`{n,}`**: Matches `n` or more occurrences.
- **`{n,m}`**: Matches between `n` and `m` occurrences.

Examples:
```ruby
/a*/    # Matches 0 or more "a"s
/a+/    # Matches 1 or more "a"s
/a{3}/  # Matches exactly 3 "a"s
```

---

#### **7. Groups and Captures**
- **`(pattern)`**: Captures the matched group for later use.
- **`(?:pattern)`**: Non-capturing group.

Examples:
```ruby
/(cat)/    # Captures "cat"
/(?:cat)/  # Matches "cat" but does not capture
```

---

#### **8. Alternation**
- **`|`**: Acts as an OR operator.
Example:
```ruby
/dog|cat/  # Matches "dog" or "cat"
```

---

#### **9. Lookahead and Lookbehind**
Ruby supports lookahead and lookbehind assertions:
- **Positive Lookahead (`(?=...)`)**: Ensures the pattern is followed by `...`.
- **Negative Lookahead (`(?!...)`)**: Ensures the pattern is not followed by `...`.
- **Positive Lookbehind (`(?<=...)`)**: Ensures the pattern is preceded by `...`.
- **Negative Lookbehind (`(?<!...)`)**: Ensures the pattern is not preceded by `...`.

Examples:
```ruby
/foo(?=bar)/  # Matches "foo" followed by "bar"
/foo(?!bar)/  # Matches "foo" not followed by "bar"
```

---

#### **10. Backreferences**
Backreferences refer to previously captured groups:
- **`\1`, `\2`, etc.**: Refer to the first, second, etc., captured groups.

Example:
```ruby
/(.)\1/    # Matches two consecutive identical characters
```

---

#### **11. Flags**
Flags modify the behavior of regular expressions:
- **`i`**: Case-insensitive matching.
- **`m`**: Multiline mode (`^` and `$` match start/end of lines).
- **`x`**: Extended mode (ignore whitespace in the regex).

Examples:
```ruby
/cat/i     # Matches "cat", "CAT", etc.
/^cat$/m   # Matches "cat" at the start/end of lines
```

---

#### **12. Escape Sequences**
Escape sequences match special characters:
- **`\n`**: Matches a newline.
- **`\t`**: Matches a tab.
- **`\b`**: Matches a word boundary.

Example:
```ruby
/\bcat\b/  # Matches "cat" as a whole word
```

---

#### **13. Substitution**
Substitution allows replacing matched patterns:
Example:
```ruby
"hello world".gsub(/world/, "Ruby")  # => "hello Ruby"
```

---

#### **14. Unicode Support**
Ruby regex supports Unicode:
- **`\p{}`**: Matches Unicode properties.
- **`\P{}`**: Matches the negation of Unicode properties.

Examples:
```ruby
/\p{Lu}/   # Matches uppercase Unicode letters
/\p{Ll}/   # Matches lowercase Unicode letters
```

---

### **Notation Summary**

| **Symbol** | **Meaning**                                |
|------------|--------------------------------------------|
| `.`        | Any character except newline              |
| `^`        | Start of string                           |
| `$`        | End of string                             |
| `*`        | 0 or more occurrences                     |
| `+`        | 1 or more occurrences                     |
| `?`        | 0 or 1 occurrence                         |
| `{n}`      | Exactly `n` occurrences                   |
| `{n,}`     | `n` or more occurrences                   |
| `{n,m}`    | Between `n` and `m` occurrences           |
| `[abc]`    | Any character in `abc`                    |
| `[^abc]`   | Any character not in `abc`                |
| `(x)`      | Capturing group                           |
| `(?:x)`    | Non-capturing group                       |
| `x|y`      | Matches `x` or `y`                        |
| `\d`       | Digit (`[0-9]`)                           |
| `\D`       | Non-digit                                 |
| `\w`       | Word character (`[a-zA-Z0-9_]`)           |
| `\W`       | Non-word character                        |
| `\s`       | Whitespace                                |
| `\S`       | Non-whitespace                            |
| `(?=x)`    | Positive lookahead                        |
| `(?!x)`    | Negative lookahead                        |
| `(?<=x)`   | Positive lookbehind                       |
| `(?<!x)`   | Negative lookbehind                       |
| `\1`       | Backreference to the first group          |

---

### **Practical Examples**
#### Match Phone Numbers:
```ruby
/\d{3}-\d{4}/  # Matches "123-4567"
```

#### Validate Emails:
```ruby
/^[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,}$/i
```

#### Extract Words:
```ruby
/\b\w+\b/
```

---

Ruby's regex syntax is versatile and powerful, making it ideal for text processing and pattern matching tasks. Let me know if you'd like examples applied to specific scenarios!