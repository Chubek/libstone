# Blocks, Procs, Lambdas, and Closures in Ruby 3+

Let me explain each concept and then compare them in the context of Ruby 3+.

## 1. Blocks

**Explanation:**
Blocks are chunks of code enclosed between `do..end` or curly braces `{}`. They are not objects themselves but can be passed to methods.

```ruby
# Using do..end
[1, 2, 3].each do |num|
puts num * 2
end

# Using curly braces
[1, 2, 3].each { |num| puts num * 2 }
```

**Key Characteristics:**
- Not objects (can't be assigned to variables)
- Implicitly passed to methods
- Use `yield` or `&block` parameter to execute in a method
- Limited to single use in a method call

## 2. Procs

**Explanation:**
Procs are objects that encapsulate blocks of code, allowing them to be stored in variables and passed around.

```ruby
double = Proc.new { |x| x * 2 }
puts double.call(4) # => 8
```

**Key Characteristics:**
- Objects (instances of `Proc` class)
- Can be stored in variables
- Don't enforce argument count (missing args become nil)
- Return from the enclosing method when `return` is called

## 3. Lambdas

**Explanation:**
Lambdas are a special kind of Proc with slightly different behavior.

```ruby
square = lambda { |x| x * x }
# Or using modern syntax:
square = ->(x) { x * x }
puts square.call(5) # => 25
```

**Key Characteristics:**
- Type of Proc (lambda? returns true)
- Enforce argument count (raise ArgumentError if wrong)
- Return only from themselves, not the enclosing method
- More like methods in behavior

## 4. Closures

**Explanation:**
Closures are blocks, procs, or lambdas that remember the context (variables, self) in which they were created, even if that context is no longer in scope.

```ruby
def multiplier(factor)
->(x) { x * factor } # Remembers 'factor' even after method returns
end

times_two = multiplier(2)
puts times_two.call(5) # => 10
```

**Key Characteristics:**
- Capture and remember their binding (local variables, self, etc.)
- Work the same way in blocks, procs, and lambdas
- Allow for powerful functional programming patterns

## Comparison Table

| Feature          | Blocks               | Procs                 | Lambdas               | Closures              |
|------------------|----------------------|-----------------------|-----------------------|-----------------------|
| Object?          | No                   | Yes                   | Yes                   | N/A (implementation)  |
| Storable         | No                   | Yes                   | Yes                   | Yes                   |
| Argument checking| Loose                | Loose                 | Strict                | Depends on type       |
| Return behavior  | Returns from method  | Returns from method   | Returns from itself   | Depends on type       |
| Syntax           | `do..end` or `{}`    | `Proc.new {}`         | `-> {}` or `lambda {}`| Implemented via above |
| Closure behavior | Yes                  | Yes                   | Yes                   | Yes                   |

## Key Differences

1. **Argument handling**: Lambdas check argument count, Procs and blocks don't
2. **Return behavior**: 
   - `return` in lambda exits just the lambda
   - `return` in proc or block exits the enclosing method
3. **Object nature**: Only blocks aren't objects
4. **Closures**: All can serve as closures, remembering their creation context

## Ruby 3+ Notes

- Ruby 3 maintains the same behavior for these concepts
- The `->` lambda syntax is preferred over `lambda` for brevity
- Ruby 3 introduced numbered block parameters (`_1`, `_2` etc.) which work in all of these:
```ruby
proc = -> { _1 * _2 }
proc.call(3, 4) # => 12
```

Understanding these differences helps choose the right tool for tasks involving reusable code blocks and functional programming patterns in Ruby.