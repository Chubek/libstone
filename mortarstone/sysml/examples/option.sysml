type Option = None | Some(int);

fn main() -> int = {
    match Some(42) with
    | None => 1
    | Some(x) => { print_int(x); 0 }
    end
};
