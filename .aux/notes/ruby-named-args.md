In Ruby, there are **named parameters** (also called **keyword arguments**), but they work differently from Python's implementation. Here's a detailed comparison:

---

### **Named Parameters in Ruby vs. Python**

| Feature                | Ruby (3.0+)                          | Python                               |
|------------------------|--------------------------------------|--------------------------------------|
| **Syntax Definition**  | `def foo(bar:)` or `def foo(bar: 'default')` | `def foo(bar='baz')` |
| **Calling**           | `foo(bar: 'baz')` (must use `:` symbol) | `foo(bar='baz')` (optional `=`) |
| **Required Args**     | `def foo(bar:)` (missing raises `ArgumentError`) | No strict required keyword args (unless `*` is used) |
| **Default Values**    | `def foo(bar: 'default')`            | `def foo(bar='default')`             |
| **Order Flexibility** | Can be passed in any order            | Can be passed in any order           |
| **Double Splat (`**`)** | `def foo(**kwargs)` (collects extra kwargs) | `def foo(**kwargs)` (same) |
| **Mandatory Keywords** | `def foo(bar:, baz:)` (both required) | `def foo(*, bar, baz)` (PEP 3102) |

---

### **Ruby Named Parameters (Keyword Arguments)**
#### **1. Basic Syntax**
```ruby
# Definition
def greet(name:, age: 30) 
puts "Hello #{name}, age #{age}"
end

# Calling
greet(name: "Alice")       #=> "Hello Alice, age 30"
greet(name: "Bob", age: 25) #=> "Hello Bob, age 25"
```

#### **2. Required Named Parameters**
If no default is given, the argument is **required**:
```ruby
def connect(host:, port:)
puts "Connecting to #{host}:#{port}"
end

connect(host: "example.com", port: 80) # Works
connect(host: "example.com") #=> ArgumentError (missing keyword: port)
```

#### **3. Collecting Extra Keyword Args (`**kwargs`)**
```ruby
def config(**options)
puts options.inspect
end

config(server: "nginx", port: 80)
#=> {:server=>"nginx", :port=>80}
```

#### **4. Mixed Positional and Named Parameters**
```ruby
def create_user(name, email:, admin: false)
puts "Name: #{name}, Email: #{email}, Admin: #{admin}"
end

create_user("Alice", email: "alice@example.com")
#=> "Name: Alice, Email: alice@example.com, Admin: false"
```

---

### **Key Differences from Python**
1. **Syntax**  
- Ruby **requires a colon (`:`)** in both definition and calling (`foo(bar: 'baz')`).  
- Python allows either `foo(bar='baz')` or `foo(**{'bar': 'baz'})`.

2. **Required Keyword Arguments**  
- Ruby enforces them by default if no default is given.  
- Python requires `*` to enforce keyword-only args (`def foo(*, bar, baz)`).

3. **Default Values**  
- Ruby: `def foo(bar: 'default')`  
- Python: `def foo(bar='default')`

4. **Order Flexibility**  
Both allow passing named args in any order.

---

### **Ruby 3.0+ Improvements**
- **Explicit Separation of Positional and Keyword Args**  
Ruby 3 enforces stricter separation to avoid confusion:
```ruby
# Ruby 2.7+: Warns if mixing
# Ruby 3.0+: Raises ArgumentError
def foo(a, b: 1); end
foo(1, { b: 2 }) #=> Ruby 3: Error (use explicit keyword args)
foo(1, b: 2)     #=> Correct
```

- **Forwarding Args (`...`)**  
Ruby 3 allows forwarding all args, including keywords:
```ruby
def delegate(...)
target_method(...)
end
```

---

### **Conclusion**
Yes, Ruby has named parameters (keyword arguments), but:
- **Stricter syntax** (`bar:` instead of `bar=`).
- **Required by default** if no default is given.
- **More explicit separation** between positional and keyword args in Ruby 3+.

For Python-like behavior, use defaults:
```ruby
def foo(bar: 'baz')
puts bar
end
foo(bar: 'qux') #=> "qux"
```