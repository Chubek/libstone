type Option = None | Some(int);

fn add(x: int, y: int) -> int = x + y;
fn make_adder(n: int) = fn(x: int) => add(n, x);

fn main() -> int = {
  let f = make_adder(40);
  let v = f(2);
  print_int(v);
  let p = alloc(8);
  store(p, v);
  print_int(load(p));
  free(p);
  match Some(v) with
  | None => 1
  | Some(x) => if x == 42 then 0 else 2
  end
};
