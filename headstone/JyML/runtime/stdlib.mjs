// Dependency-free browser/Node host operations. JyML's primitive ABI uses
// BigInt, Number, scalar strings, Uint8Array, native arrays and tagged options.
const option = value => value === undefined ? {tag: -1n, payload: undefined} : {tag: -2n, payload: value};
const checked = operation => {
    try { return {tag: -3n, payload: operation()}; }
    catch (error) { return {tag: -4n, payload: String(error.message ?? error)}; }
};
function index(value, maximum) {
    if (value < 0n || value > BigInt(maximum)) throw new RangeError("JyML: integer out of range");
    return Number(value);
}
export const bytes_length = bytes => BigInt(bytes.length);
export const bytes_concat = a => b => {
    const out = new Uint8Array(a.length + b.length);
    out.set(a); out.set(b, a.length); return out;
};
export const bytes_get = bytes => i => BigInt(bytes[index(i, bytes.length - 1)]);
export const bytes_slice = bytes => start => end => {
    const lo = index(start, bytes.length), hi = index(end, bytes.length);
    if (lo > hi) throw new RangeError("JyML: reversed byte slice");
    return bytes.slice(lo, hi);
};
export const bytes_from_array = array => Uint8Array.from(array, n => index(n, 255));
export const bytes_to_array = bytes => Array.from(bytes, BigInt);
export const utf8_encode = text => new TextEncoder().encode(text);
export const utf8_decode = bytes => checked(() => new TextDecoder("utf-8", {fatal: true}).decode(bytes));
export const unicode_normalize = text => text.normalize("NFC");
export const unicode_upper = text => text.toUpperCase();
export const unicode_lower = text => text.toLowerCase();
export const string_split = sep => text => text.split(sep);
export const string_join = sep => parts => parts.join(sep);
export const string_trim = text => text.trim();
export const string_contains = needle => text => text.includes(needle);
export const int_parse = text => checked(() => {
    if (!/^[+-]?[0-9]+$/.test(text)) throw new Error("expected decimal integer");
    return BigInt(text);
});
export const int_format = value => String(value);
export const float_format = value => String(value);
export const float_sqrt = Math.sqrt;
export const float_sin = Math.sin;
export const float_cos = Math.cos;
export const float_floor = Math.floor;
export const log_info = text => { console.log(text); };
export const log_error = text => { console.error(text); };
export const monotonic_ms = () => performance.now();
export const epoch_ms = () => BigInt(Date.now());
export const delay = ms => new Promise(resolve => {
    setTimeout(resolve, index(ms, 2147483647));
});
function jsonNumber(value) {
    if (typeof value === "number" && (!Number.isFinite(value) ||
            (Number.isInteger(value) && !Number.isSafeInteger(value))))
        throw new RangeError("JSON number outside supported finite/safe integer range");
    return value;
}
export const json_parse = text => checked(() => JSON.stringify(JSON.parse(text, (_, value) => jsonNumber(value))));
export const json_string = value => JSON.stringify(value);
export const json_bool = value => JSON.stringify(value);
export const json_int = value => {
    if (value < -9007199254740991n || value > 9007199254740991n)
        throw new RangeError("JSON integer outside supported safe range");
    return String(value);
};
export const json_get = text => key => {
    const value = JSON.parse(text);
    return option(value !== null && typeof value === "object" && Object.hasOwn(value, key)
        ? JSON.stringify(value[key]) : undefined);
};
export const json_as_string = text => {
    const value = JSON.parse(text);
    return option(typeof value === "string" ? value : undefined);
};
export const json_as_bool = text => {
    const value = JSON.parse(text);
    return option(typeof value === "boolean" ? value : undefined);
};
export const json_as_int = text => {
    const value = JSON.parse(text);
    return option(Number.isSafeInteger(value) ? BigInt(value) : undefined);
};
export const json_array = entries => "[" + entries.join(",") + "]";
export const json_object = entries => {
    const keys = new Set();
    return "{" + entries.map(([key, value]) => {
        if (keys.has(key)) throw new Error("duplicate JSON object key");
        keys.add(key);
        return JSON.stringify(key) + ":" + value;
    }).join(",") + "}";
};
export const url_resolve = base => reference => checked(() => new URL(reference, base).href);
export const url_encode = encodeURIComponent;
export const url_decode = value => checked(() => decodeURIComponent(value));
export const url_origin = text => checked(() => new URL(text).origin);
export const fetch_get = async url => {
    const response = await fetch(url);
    if (!response.ok) throw new Error("HTTP " + response.status);
    return response.text();
};
export const fetch_bytes = async url => {
    const response = await fetch(url);
    if (!response.ok) throw new Error("HTTP " + response.status);
    return new Uint8Array(await response.arrayBuffer());
};
export const fetch_post_json = url => async body => {
    const response = await fetch(url, {method: "POST", headers: {"Content-Type": "application/json"}, body});
    if (!response.ok) throw new Error("HTTP " + response.status);
    return response.text();
};
export const crypto_sha256 = async data => new Uint8Array(await globalThis.crypto.subtle.digest("SHA-256", data));
export const crypto_random = count => globalThis.crypto.getRandomValues(new Uint8Array(index(count, 65536)));
export const hash_fnv1a64 = bytes => {
    let h = 14695981039346656037n;
    for (const byte of bytes) h = BigInt.asUintN(64, (h ^ BigInt(byte)) * 1099511628211n);
    return h;
};
export const hex = bytes => Array.from(bytes, byte => byte.toString(16).padStart(2, "0")).join("");
export const shell_quote = text => "'" + text.replaceAll("'", "'\\''") + "'";
export const shell_join = args => args.map(shell_quote).join(" ");
export const tty_print = text => { console.log(text); };
export const tty_bold = text => "\u001b[1m" + text + "\u001b[0m";
export const tty_is_terminal = () => Boolean(globalThis.process?.stdout?.isTTY);
export const webidl_u32 = value => BigInt(index(value, 4294967295));
export const webidl_i32 = value => {
    if (value < -2147483648n || value > 2147483647n) throw new RangeError("JyML: signed 32-bit integer out of range");
    return value;
};
export const webidl_finite = value => {
    if (!Number.isFinite(value)) throw new RangeError("JyML: expected finite number");
    return value;
};

function registry() {
    const values = new Map(); let next = 1n;
    return {
        add(value) { const id = next++; values.set(id, value); return id; },
        get(id) { if (!values.has(id)) throw new TypeError("JyML: invalid or released handle"); return values.get(id); },
        remove(id) { if (!values.delete(id)) throw new TypeError("JyML: invalid or released handle"); }
    };
}
const tables = registry();
export const table_create = () => tables.add(new Map());
export const table_set = id => key => value => { tables.get(id).set(key, value); };
export const table_get = id => key => option(tables.get(id).get(key));
export const table_remove = id => key => tables.get(id).delete(key);
export const table_size = id => BigInt(tables.get(id).size);
export const table_release = id => tables.remove(id);

const channels = registry();
export const channel_create = () => channels.add({queue: [], waiting: [], closed: false});
export const channel_send = id => value => {
    const ch = channels.get(id);
    if (ch.closed) throw new Error("JyML: send on closed channel");
    if (ch.waiting.length) ch.waiting.shift()(option(value));
    else ch.queue.push(value);
};
export const channel_receive = id => {
    const ch = channels.get(id);
    if (ch.queue.length) return Promise.resolve(option(ch.queue.shift()));
    if (ch.closed) return Promise.resolve(option(undefined));
    return new Promise(resolve => ch.waiting.push(resolve));
};
export const channel_close = id => {
    const ch = channels.get(id);
    ch.closed = true;
    for (const waiter of ch.waiting.splice(0)) waiter(option(undefined));
};
export const channel_release = id => { channel_close(id); channels.remove(id); };

const blobs = registry();
export const blob_create = mime => bytes => blobs.add(new Blob([bytes], {type:mime}));
export const blob_size = id => BigInt(blobs.get(id).size);
export const blob_type = id => blobs.get(id).type;
export const blob_bytes = async id => new Uint8Array(await blobs.get(id).arrayBuffer());
export const blob_release = id => blobs.remove(id);

// A bounded S-expression reader: atoms and parentheses, including JSON-style
// quoted strings. Returns canonical text, rejecting trailing forms.
export const sexpr_parse = text => checked(() => {
    let i = 0;
    function space() { while (i < text.length && /\s/.test(text[i])) i++; }
    function form(depth) {
        if (depth > 256) throw new Error("S-expression nesting limit");
        space();
        if (i >= text.length) throw new Error("unexpected end");
        if (text[i] === "(") {
            i++; const children = []; space();
            while (text[i] !== ")") { children.push(form(depth + 1)); space(); }
            i++; return "(" + children.join(" ") + ")";
        }
        if (text[i] === ")") throw new Error("unexpected closing parenthesis");
        if (text[i] === '"') {
            const start = i++;
            while (i < text.length) {
                if (text[i] === "\\") { i += 2; continue; }
                if (text[i++] === '"') return JSON.stringify(JSON.parse(text.slice(start, i)));
            }
            throw new Error("unterminated quoted atom");
        }
        const start = i;
        while (i < text.length && !/[\s()"]/.test(text[i])) i++;
        return text.slice(start, i);
    }
    const value = form(0); space();
    if (i !== text.length) throw new Error("trailing S-expression");
    return value;
});

// Deliberately restricted flat configuration readers. Unsupported syntax
// fails rather than being silently interpreted as a different document.
function flatConfig(text, separator, yaml) {
    const value = Object.create(null);
    const lines = text.split(/\r?\n/);
    for (let i = 0; i < lines.length; i++) {
        const line = lines[i];
        if (!line.trim() || line.trimStart().startsWith("#")) continue;
        const match = new RegExp("^([A-Za-z_][A-Za-z0-9_-]*)[ \\t]*" + separator + "[ \\t]*(.+?)\\s*$").exec(line);
        if (!match) throw new Error("unsupported configuration syntax at line " + (i + 1));
        const [, key, raw] = match;
        if (Object.hasOwn(value, key)) throw new Error("duplicate key at line " + (i + 1));
        let parsed;
        if (/^"(?:[^"\\\u0000-\u001f]|\\["\\/bfnrt]|\\u[0-9A-Fa-f]{4})*"$/.test(raw)) parsed = JSON.parse(raw);
        else if (/^(true|false)$/.test(raw)) parsed = raw === "true";
        else if (yaml && raw === "null") parsed = null;
        else if (/^-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$/.test(raw)) {
            parsed = Number(raw);
            if (!Number.isFinite(parsed) || (!/[.eE]/.test(raw) && !Number.isSafeInteger(parsed)))
                throw new Error("number out of range at line " + (i + 1));
        } else throw new Error("unsupported scalar at line " + (i + 1));
        value[key] = parsed;
    }
    return JSON.stringify(value);
}
export const toml_flat = text => checked(() => flatConfig(text, "=", false));
export const yaml_flat = text => checked(() => flatConfig(text, ":", true));
