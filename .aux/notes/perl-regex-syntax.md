Perl's regular expression syntax is one of the most influential and widely adopted regex syntaxes, forming the basis for many other implementations (including Ruby). Below is a formal tour of Perl regex syntax, with examples and notation.

---

### **Formal Grammar of Perl Regular Expressions**

#### **1. Basic Characters**
- **Literal Characters**: Match themselves unless they are special metacharacters.
  Example:
  ```perl
  /cat/  # Matches "cat"
  ```

#### **2. Metacharacters**
Special characters with specific meanings:
```plaintext
. ^ $ * + ? { } [ ] \ | ( )
```
To match a literal metacharacter, escape it with `\`.

Example:
```perl
/\./  # Matches a literal dot (.)
```

---

#### **3. Anchors**
Anchors specify positions in the string:
- **`^`**: Matches the beginning of the string or line.
- **`$`**: Matches the end of the string or line.
- **`\b`**: Matches a word boundary.
- **`\B`**: Matches a position that is not a word boundary.

Examples:
```perl
/^cat/    # Matches "cat" at the start of the string
/cat$/    # Matches "cat" at the end of the string
/\bcat\b/ # Matches "cat" as a whole word
```

---

#### **4. Character Classes**
Character classes match specific sets of characters:
- **`[abc]`**: Matches any one of `a`, `b`, or `c`.
- **`[^abc]`**: Matches any character except `a`, `b`, or `c`.
- **Ranges**: `[a-z]` matches any lowercase alphabetic character.

Examples:
```perl
/[aeiou]/  # Matches any vowel
/[^0-9]/   # Matches any non-digit
```

---

#### **5. Predefined Character Classes**
Perl provides shorthand for common sets of characters:
- **`\d`**: Matches any digit (`[0-9]`).
- **`\D`**: Matches any non-digit.
- **`\w`**: Matches word characters (`[a-zA-Z0-9_]`).
- **`\W`**: Matches non-word characters.
- **`\s`**: Matches whitespace (`[ \t\r\n\f]`).
- **`\S`**: Matches non-whitespace.

Examples:
```perl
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
```perl
/a*/    # Matches 0 or more "a"s
/a+/    # Matches 1 or more "a"s
/a{3}/  # Matches exactly 3 "a"s
```

---

#### **7. Groups and Captures**
- **`(pattern)`**: Captures the matched group for later use.
- **`(?:pattern)`**: Non-capturing group.

Examples:
```perl
/(cat)/    # Captures "cat"
/(?:cat)/  # Matches "cat" but does not capture
```

---

#### **8. Alternation**
- **`|`**: Acts as an OR operator.
Example:
```perl
/dog|cat/  # Matches "dog" or "cat"
```

---

#### **9. Lookahead and Lookbehind**
Perl supports lookahead and lookbehind assertions:
- **Positive Lookahead (`(?=...)`)**: Ensures the pattern is followed by `...`.
- **Negative Lookahead (`(?!...)`)**: Ensures the pattern is not followed by `...`.
- **Positive Lookbehind (`(?<=...)`)**: Ensures the pattern is preceded by `...`.
- **Negative Lookbehind (`(?<!...)`)**: Ensures the pattern is not preceded by `...`.

Examples:
```perl
/foo(?=bar)/  # Matches "foo" followed by "bar"
/foo(?!bar)/  # Matches "foo" not followed by "bar"
```

---

#### **10. Backreferences**
Backreferences refer to previously captured groups:
- **`\1`, `\2`, etc.**: Refer to the first, second, etc., captured groups.

Example:
```perl
/(.)\1/    # Matches two consecutive identical characters
```

---

#### **11. Flags**
Flags modify the behavior of regular expressions. In Perl, flags are specified after the regex delimiter (`//`):
- **`i`**: Case-insensitive matching.
- **`m`**: Multiline mode (`^` and `$` match start/end of lines).
- **`s`**: Dot (`.`) matches newline as well.
- **`x`**: Extended mode (ignore whitespace in the regex).

Examples:
```perl
/cat/i     # Matches "cat", "CAT", etc.
/^cat$/m   # Matches "cat" at the start/end of lines
```

---

#### **12. Special Escape Sequences**
Escape sequences match special characters:
- **`\n`**: Matches a newline.
- **`\t`**: Matches a tab.
- **`\r`**: Matches a carriage return.

Example:
```perl
/\n/       # Matches a newline
```

---

#### **13. Substitution**
Substitution allows replacing matched patterns using the `s///` operator:
Example:
```perl
my $text = "hello world";
$text =~ s/world/Perl/;  # Replace "world" with "Perl"
print $text;             # Output: hello Perl
```

---

#### **14. Contextual Matching**
Perl regex matches can be performed using the `=~` and `!~` operators:
- **`=~`**: Returns true if the pattern matches.
- **`!~`**: Returns true if the pattern does not match.

Examples:
```perl
my $string = "hello world";
if ($string =~ /world/) {
    print "Match found!";
}
```

---

### **Formal Notation of Perl Regex Syntax**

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
```perl
/\d{3}-\d{4}/  # Matches "123-4567"
```

#### Validate Emails:
```perl
/^[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,}$/i
```

#### Extract Words:
```perl
/\b\w+\b/
```

---

### **Key Notes**
- Perl's regex syntax is highly expressive and forms the basis for many modern regex implementations.
- Its extended features, such as lookahead, lookbehind, and flags, make it suitable for complex pattern matching and text processing tasks.

Let me know if you'd like examples applied to specific scenarios!