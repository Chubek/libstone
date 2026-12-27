// Rust cdylib implementing the same portable C ABI used in the SDK example.
// rustc --edition 2021 --crate-type cdylib foreign.rs -o libforeign.so
#[no_mangle]
pub extern "C" fn fixture_add(x: i32, y: i32) -> i32 { x.wrapping_add(y) }

#[no_mangle]
pub extern "C" fn fixture_scale(x: f64, y: f64) -> f64 { x*y }

#[no_mangle]
pub extern "C" fn fixture_echo(x: u64) -> u64 { x }
