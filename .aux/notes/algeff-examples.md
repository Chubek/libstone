Here are several practical examples of **algebraic effects and handlers** in action, drawn from real-world implementations and hypothetical scenarios:

---

### 1. **Resumable Error Handling**  
**Scenario**: A function that might fail but can recover gracefully.  
**Language**: Hypothetical JavaScript (inspired by React team’s exploration) .  
```javascript
// Declare an effect for missing data
effect Fallback { 
  perform fallback(): string 
}

function getUserName(): string {
  const name = perform fallback(); // No name? Request one from handler
  return `Hello, ${name}`;
}

// Handler provides a fallback value
handle getUserName() {
  | fallback() -> resume("Guest") // Resume with "Guest"
}
// Output: "Hello, Guest"
```
**Key Insight**: Unlike exceptions, the handler can **resume** the computation with a value, allowing recovery without unwinding the stack .

---

### 2. **State Management**  
**Scenario**: A counter with encapsulated state.  
**Language**: OCaml .  
```ocaml
effect Get : int
effect Put : int -> unit

let counter () = 
  let x = perform Get in
  perform Put (x + 1); 
  x

let run_counter init =
  let state = ref init in
  handle counter () with
  | effect Get k -> continue k !state
  | effect (Put x) k -> state := x; continue k ()
```
**Execution**:  
```ocaml
run_counter 0;; (* Output: 0, state becomes 1 *)
```
**Key Insight**: Handlers manage mutable state without exposing it to the main logic .

---

### 3. **Generators (Lazy Sequences)**  
**Scenario**: Yield values on demand.  
**Language**: OCaml .  
```ocaml
effect Yield : int -> unit

let numbers () = 
  perform (Yield 1);
  perform (Yield 2)

let rec handle_numbers () =
  match numbers () with
  | effect (Yield x) k -> 
      print_int x; 
      continue k ()  (* Resume to yield next value *)
  | () -> ()
```
**Output**: `1 2`  
**Key Insight**: Generators invert control—the handler drives the sequence .

---

### 4. **Asynchronous I/O**  
**Scenario**: Non-blocking network calls.  
**Language**: OCaml (direct-style async) .  
```ocaml
effect Recv : socket -> bytes

let echo_server socket =
  let data = perform (Recv socket) in
  send socket data

handle echo_server with
| effect (Recv sock) k -> 
    async_recv sock (fun data -> continue k data) (* Resume when data arrives *)
```
**Key Insight**: Effects enable async/await-like patterns without monads .

---

### 5. **Concurrency (Lightweight Threads)**  
**Scenario**: Cooperative multitasking.  
**Language**: OCaml .  
```ocaml
effect Fork : (unit -> unit) -> unit
effect Yield : unit

let task () = 
  perform (Fork (fun () -> print_endline "Child"));
  perform Yield;
  print_endline "Parent"

let scheduler () =
  let q = Queue.create () in
  handle task () with
  | effect (Fork f) k -> 
      Queue.add f q; continue k ()
  | effect Yield k -> 
      Queue.add (fun () -> continue k ()) q; 
      run_next_task q
```
**Output**: Non-deterministic interleaving of "Parent" and "Child".  
**Key Insight**: Handlers schedule threads without OS involvement .

---

### 6. **Ownership Tracking in Ante**  
**Scenario**: Safe resource handling in systems programming.  
**Language**: Ante .  
```ante
effect Read : Unit -> &own String

fn unsafe_read() : Unit can Read {
  let s1 = perform Read();
  let s2 = perform Read(); // Error: s1 still in scope
}

fn safe_handler(resource: &own String) {
  handle unsafe_read() {
    | Read() -> resume resource // Must ensure no double-borrows
  }
}
```
**Key Insight**: Handlers enforce ownership rules statically .

---

### Key Takeaways  
1. **Modularity**: Effects separate logic from implementation (e.g., I/O handlers) .  
2. **Control Flow**: Handlers enable generators, coroutines, and concurrency .  
3. **Safety**: Static checks prevent resource leaks (e.g., Ante’s ownership) .  

For deeper dives, explore OCaml’s multicore extensions  or Koka’s algebraic effects .
