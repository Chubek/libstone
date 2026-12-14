In Ruby, the `%`-prefixed constructs used for denoting literals are referred to as **generalized string literals**. These are shorthand ways to define strings, arrays, or other literal types in Ruby, using delimiters for flexibility and readability. These constructs allow you to avoid escaping special characters, making them useful for working with complex syntax.

Besides `%q` and `%Q`, there are several other `%`-prefix constructs in Ruby, each serving a specific purpose:

### Generalized String Literals

- **`%q`**: Single-quoted string literal (no interpolation or escape sequences).
```ruby
str = %q(This is a 'single-quoted' string.)
```

- **`%Q`**: Double-quoted string literal (supports interpolation and escape sequences).
```ruby
str = %Q(This is a "double-quoted" string with interpolation: #{1 + 1}.)
```

### Array Literals

- **`%w`**: Array of words (space-separated, single-quoted, no interpolation or escape sequences).
```ruby
arr = %w(foo bar baz)
# => ["foo", "bar", "baz"]
```

- **`%W`**: Array of words (space-separated, double-quoted, supports interpolation and escape sequences).
```ruby
arr = %W(foo bar #{1 + 1})
# => ["foo", "bar", "2"]
```

### Symbol Literals

- **`%i`**: Array of symbols (space-separated, single-quoted, no interpolation or escape sequences).
```ruby
symbols = %i(foo bar baz)
# => [:foo, :bar, :baz]
```

- **`%I`**: Array of symbols (space-separated, double-quoted, supports interpolation and escape sequences).
```ruby
symbols = %I(foo bar #{:baz})
# => [:foo, :bar, :baz]
```

### Regular Expression Literals

- **`%r`**: Regular expression literal.
```ruby
regex = %r(\d+)
"123" =~ regex # => 0
```

### Custom Delimiters in Generalized Literals

For all `%` constructs, you can choose custom delimiters to wrap your content. Ruby supports a wide range of delimiters, including parentheses (`()`), square brackets (`[]`), braces (`{}`), angle brackets (`<>`), slashes (`//`), and even arbitrary characters. For example:

```ruby
str = %q|This is a string with | delimiters.|
arr = %w{foo bar baz}
regex = %r!https?://\S+!
```

The opening delimiter determines the closing delimiter, and Ruby automatically matches them.

### Summary Table

| Construct | Type                 | Interpolation | Escape Sequences |
|-----------|----------------------|---------------|------------------|
| `%q`      | Single-quoted string | No            | No               |
| `%Q`      | Double-quoted string | Yes           | Yes              |
| `%w`      | Array of words       | No            | No               |
| `%W`      | Array of words       | Yes           | Yes              |
| `%i`      | Array of symbols     | No            | No               |
| `%I`      | Array of symbols     | Yes           | Yes              |
| `%r`      | Regular expression   | N/A           | N/A              |

### Execution Notes

To execute any of these constructs, save the code in a `.rb` file and run it with `ruby(1)`:

```bash
ruby your_script.rb
``` 

Alternatively, experiment interactively using `irb(1)`:

```bash
irb
```