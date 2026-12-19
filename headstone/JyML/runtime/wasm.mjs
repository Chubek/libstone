// WebAssembly host bridge. No implicit downloads or ambient imports.
const instances = new Map();
let next = 1n;
function instance(id) {
    if (!instances.has(id)) throw new TypeError("JyML WASM: unknown or released instance");
    return instances.get(id);
}
function bounded(n, min, max) {
    if (typeof n !== "bigint" || n < min || n > max) throw new RangeError("JyML WASM: integer out of range");
    return Number(n);
}
function exported(id, name, kind) {
    const value = instance(id).exports[name];
    if (kind === "function" ? typeof value !== kind : !(value instanceof WebAssembly.Memory))
        throw new TypeError("JyML WASM: missing or incompatible export " + name);
    return value;
}
export const wasm_validate = bytes => WebAssembly.validate(bytes);
export const wasm_instantiate = bytes => {
    const module = new WebAssembly.Module(bytes);
    if (WebAssembly.Module.imports(module).length)
        throw new TypeError("JyML WASM: imported capabilities are not supported");
    const result = new WebAssembly.Instance(module);
    const id = next++;
    instances.set(id, result);
    return id;
};
export const wasm_release = id => { instance(id); instances.delete(id); };
export const wasm_exports = id => Object.keys(instance(id).exports);
export const wasm_call_i32 = id => name => args => {
    const result = exported(id, name, "function")(...args.map(x => bounded(x, -2147483648n, 2147483647n)));
    if (!Number.isInteger(result) || result < -2147483648 || result > 2147483647)
        throw new TypeError("JyML WASM: expected an i32 result");
    return BigInt(result);
};
export const wasm_call_i64 = id => name => args => {
    for (const x of args) if (x < -(1n << 63n) || x >= 1n << 63n)
        throw new RangeError("JyML WASM: i64 argument out of range");
    const result = exported(id, name, "function")(...args);
    if (typeof result !== "bigint") throw new TypeError("JyML WASM: expected an i64 result");
    return result;
};
export const wasm_call_f64 = id => name => args => {
    const result = exported(id, name, "function")(...args);
    if (typeof result !== "number") throw new TypeError("JyML WASM: expected a numeric result");
    return result;
};
export const wasm_memory_size = id => name => BigInt(exported(id, name, "memory").buffer.byteLength);
export const wasm_memory_grow = id => name => pages =>
    BigInt(exported(id, name, "memory").grow(bounded(pages, 0n, 65536n)));
function view(id, name, offset, length) {
    const buffer = exported(id, name, "memory").buffer;
    const start = bounded(offset, 0n, BigInt(buffer.byteLength));
    const size = bounded(length, 0n, BigInt(buffer.byteLength - start));
    return new Uint8Array(buffer, start, size);
}
export const wasm_read = id => name => offset => length => view(id, name, offset, length).slice();
export const wasm_write = id => name => offset => bytes => { view(id, name, offset, BigInt(bytes.length)).set(bytes); };
