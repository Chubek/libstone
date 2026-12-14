In Ruby, operator methods are special methods that correspond to the built-in operators in Ruby, such as `+`, `-`, `*`, `/`, `==`, and many others. These operators are syntactic sugar for method calls, meaning they can be overridden or defined for custom classes, allowing objects to behave in intuitive ways when certain operations are applied.

### Key Points

#### 1. **Operators as Methods**
In Ruby, most operators are implemented as methods on objects. For example, the addition operator `+` is implemented as the `+` method on Ruby's `Numeric` class.

```ruby
# These are equivalent
result = 2 + 3
result = 2.+(3)
```

#### 2. **Overriding Operator Methods**
You can define or override operator methods in your own classes. This enables you to customize how your objects interact with operators.

```ruby
class Vector
  attr_accessor :x, :y

  def initialize( x, y )
    @x, @y = x, y
  end

  # Define addition operator for Vector
  def +( other )
    Vector.new self.x + other.x, self.y + other.y
  end

  # Define string representation for printing
  def to_s
    "(#{x}, #{y})"
  end
end

v1 = Vector.new 1, 2
v2 = Vector.new 3, 4

result = v1 + v2
puts result # Output: (4, 6)
```

#### 3. **Common Operator Methods**
Ruby provides methods corresponding to many common operators. Below is a list of frequently used operator methods:

| Operator | Method Name | Example of Use |
|----------|-------------|----------------|
| `+`      | `+`         | `a + b` -> `a.+(b)` |
| `-`      | `-`         | `a - b` -> `a.-(b)` |
| `*`      | `*`         | `a * b` -> `a.*(b)` |
| `/`      | `/`         | `a / b` -> `a./(b)` |
| `%`      | `%`         | `a % b` -> `a.%(b)` |
| `**`     | `**`        | `a ** b` -> `a.**(b)` |
| `==`     | `==`        | `a == b` -> `a.==(b)` |
| `!=`     | `!=`        | `a != b` -> `a.!=(b)` |
| `<`      | `<`         | `a < b` -> `a.<(b)` |
| `>`      | `>`         | `a > b` -> `a.>(b)` |
| `<=`     | `<=`        | `a <= b` -> `a.<=(b)` |
| `>=`     | `>=`        | `a >= b` -> `a.>=(b)` |
| `<<`     | `<<`        | `a << b` -> `a.<<(b)` |
| `>>`     | `>>`        | `a >> b` -> `a.>>(b)` |
| `&`      | `&`         | `a & b` -> `a.&(b)` |
| `|`      | `|`         | `a | b` -> `a.|(b)` |
| `~`      | `~`         | `~a` -> `a.~` |
| `!`      | `!`         | `!a` -> `a.!` |
| `[]`     | `[]`        | `a[b]` -> `a.[](b)` |
| `[]=`    | `[]=`       | `a[b] = c` -> `a.[]=(b, c)` |

#### 4. **Custom Operator Methods**
You can define custom behavior for operators like `==`, `<`, `>`, or `[]` to suit your application. This is particularly useful when designing domain-specific classes.

```ruby
class Matrix
  def initialize( rows )
    @rows = rows
  end

  # Define element access using `[]`
  def []( row, col )
    @rows[row][col]
  end

  # Define element assignment using `[]=`
  def []=( row, col, value )
    @rows[row][col] = value
  end
end

matrix = Matrix.new [[1, 2], [3, 4]]
puts matrix[0, 1] # Output: 2
matrix[0, 1] = 5
puts matrix[0, 1] # Output: 5
```

#### 5. **Unary Operator Methods**
Unary operators such as `+`, `-`, `~`, and `!` can also be overridden.

```ruby
class Number
  attr_reader :value

  def initialize( value )
    @value = value
  end

  # Define unary minus operator
  def -@
    Number.new(-value)
  end

  def to_s
    value.to_s
  end
end

num = Number.new 5
puts -num # Output: -5
```

#### 6. **Comparison Operators**
Ruby's comparison operators (`<`, `<=`, `>`, `>=`) can be implemented using the `<=>` method (spaceship operator), which returns:
- `-1` if the first operand is less than the second,
- `0` if they are equal,
- `1` if the first operand is greater than the second.

```ruby
class Person
attr_accessor :age

def initialize( age )
@age = age
end

# Define comparison using the spaceship operator
def <=>( other )
age <=> other.age
end
end

p1 = Person.new 25
p2 = Person.new 30

puts p1 < p2 # Output: true
puts p1 > p2 # Output: false
```

#### 7. **Best Practices**
- When overriding operator methods, ensure the behavior is intuitive and consistent with Ruby's conventions.
- Use operator methods to enhance readability and usability of your classes, but avoid overloading them unnecessarily.

---

### Execution Notes
Save your code in a `.rb` file and run it with `ruby(1)`:

```bash
ruby your_script.rb
```

Alternatively, for interactive testing, use `irb(1)`:

```bash
irb
```