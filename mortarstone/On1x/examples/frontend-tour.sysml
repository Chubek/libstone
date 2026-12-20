type Option = None | Some(int);
extern fn putchar(c: int) -> int;
fn fact(n: int) -> int =
  if n <= 1 then 1 else n * fact(n - 1);
fn main() -> int = {
  let x = fact(5);
  print_int(x);
  let p = alloc(8);
  store(p, x);
  print_int(load(p));
  free(p);
  0
};
