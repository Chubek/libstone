fn main() -> int = {
  let x = 10;
  let saved = fn(y: int) => x + y;
  { let x = 20; print_int(x); };
  saved(1)
};
