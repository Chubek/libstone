fn fact(n: int) -> int = if n <= 1 then 1 else n * fact(n - 1);
fn main() -> int = { print_int(fact(5)); 0 };
