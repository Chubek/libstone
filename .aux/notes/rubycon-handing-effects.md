In Ruby, handling effects (such as managing state or performing side-effects) and catching errors is primarily done using exception handling mechanisms, blocks, and functional programming techniques. Below is an explanation of the key approaches:

---

### **1. Exception Handling**

Ruby uses `begin...rescue...ensure` blocks to handle errors and perform cleanup actions. Exceptions are instances of the `Exception` class or its subclasses.

#### Syntax
```ruby
begin
# Code that might raise an exception
rescue SpecificError => e
# Handle specific error
puts "Caught error: #{e.message}"
rescue AnotherError
# Handle another error
puts "Caught another error"
else
# Code to execute if no exception was raised
puts "No errors occurred"
ensure
# Code that always runs (cleanup actions)
puts "This always runs"
end
```

#### Key Features:
- **`rescue`**: Catches specific exceptions. If no class is specified, it defaults to `StandardError`.
- **`else`**: Runs when no exception occurs.
- **`ensure`**: Always executes, regardless of whether an exception was raised or not.

#### Example
```ruby
begin
num = Integer("invalid")
rescue ArgumentError
puts "Invalid number format"
ensure
puts "Finished processing"
end
```

---

### **2. Using `raise` to Signal Errors**

You can raise exceptions explicitly using the `raise` keyword.

#### Syntax
```ruby
raise "An error occurred"
raise SpecificError, "Message"
```

#### Example
```ruby
def divide( a, b )
raise ZeroDivisionError, "Cannot divide by zero" if b == 0
a / b
end

begin
divide 10, 0
rescue ZeroDivisionError => e
puts e.message
end
```

---

### **3. Functional Error Handling with `catch` and `throw`**

Ruby provides `catch` and `throw` for non-local control flow, which can be used to handle effects or errors functionally.

#### Syntax
```ruby
catch( :symbol ) do
throw( :symbol, "Value to return" ) if condition
end
```

#### Example
```ruby
result = catch( :exit ) do
(1..10).each do |i|
throw :exit, "Stopped at #{i}" if i > 5
end
end

puts result
```

---

### **4. Error Handling in Iterators**

Iterators like `each` and functional methods like `map` can include error handling directly.

#### Example
```ruby
values = [1, 2, "three", 4]

results = values.map do |value|
begin
Integer(value)
rescue ArgumentError
nil
end
end

puts results.inspect
```

---

### **5. Logging and Reporting Effects**

For handling side-effects such as logging or debugging, Ruby provides tools like `Logger` from the standard library.

#### Example
```ruby
require 'logger'

logger = Logger.new(STDOUT)
begin
raise "An intentional error"
rescue => e
logger.error "Caught exception: #{e.message}"
end
```

---

### **6. Custom Error Classes**

You can define custom error classes to represent specific types of exceptions.

#### Syntax
```ruby
class MyError < StandardError; end
```

#### Example
```ruby
class DivisionError < StandardError; end

def safe_divide( a, b )
raise DivisionError, "Cannot divide by zero" if b == 0
a / b
end

begin
safe_divide 10, 0
rescue DivisionError => e
puts e.message
end
```

---

### **7. Functional Error Handling with Blocks**

Pass blocks to methods for handling effects or errors locally.

#### Example
```ruby
def with_error_handling
yield
rescue => e
puts "Error occurred: #{e.message}"
end

with_error_handling do
raise "Something went wrong"
end
```

---

### **8. The `retry` Keyword**

Use `retry` to reattempt a block of code after catching an error.

#### Example
```ruby
attempt = 0

begin
attempt += 1
raise "Temporary failure" if attempt < 3
rescue => e
puts e.message
retry if attempt < 3
end
```

---

### **Comparison of Techniques**

| **Technique**         | **Use Case**                                      | **Advantages**                                | **Disadvantages**                          |
|------------------------|--------------------------------------------------|-----------------------------------------------|--------------------------------------------|
| **`begin...rescue...ensure`** | General error handling                          | Clear structure, ensures cleanup              | Verbose for simpler cases                  |
| **`raise`**            | Explicitly signaling errors                      | Easy to signal errors                         | Requires `rescue` to handle                |
| **`catch...throw`**    | Functional control flow                          | Non-local error handling                      | Harder to debug                            |
| **Custom Error Classes** | Represent domain-specific errors                | Improves error semantics                      | Adds complexity                            |
| **Logging (`Logger`)** | Reporting effects or debugging                   | Useful for production environments            | Does not handle the error itself           |
| **Functional Blocks**  | Localized error handling                         | Simplifies handling for specific cases        | Limited to block scope                     |
| **`retry`**            | Retrying operations                              | Useful for transient errors                   | Can lead to infinite loops if misused      |

---

### Recommendations

- Use `begin...rescue...ensure` for general-purpose error handling.
- Use `catch...throw` for functional or control-flow-based error management.
- Define custom error classes for domain-specific errors to improve code readability and maintainability.
- Use `Logger` for reporting errors and debugging in production systems.
- Be cautious with `retry` to avoid infinite loops.

These techniques provide flexibility and enable robust handling of effects and errors in Ruby programs.