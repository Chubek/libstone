// Portable JyML host bindings. Bundled by jymlc in both HTML and ES modules.
function checked(f) {
    try { return {tag: -3n, payload: f()}; }
    catch (e) { return {tag: -4n, payload: String(e.message ?? e)}; }
}
const option = x => x == null ? {tag: -1n, payload: undefined} : {tag: -2n, payload: x};
function requireValue(ok, message) {
    if (!ok) throw new RangeError(message);
}

export function base64_encode(bytes) {
    const chunks = [];
    for (let i = 0; i < bytes.length; i += 8192)
        chunks.push(String.fromCharCode(...bytes.subarray(i, i + 8192)));
    return btoa(chunks.join(""));
}
export const base64_encode_url = bytes =>
    base64_encode(bytes).replaceAll("+", "-").replaceAll("/", "_").replace(/=+$/, "");
function decode64(input, url) {
    const raw = url ? input.replaceAll("-", "+").replaceAll("_", "/") : input;
    const bytes = Uint8Array.from(atob(raw), c => c.charCodeAt(0));
    requireValue((url ? base64_encode_url(bytes) : base64_encode(bytes)) === input,
        "noncanonical base64");
    return bytes;
}
export const base64_decode = input => checked(() => decode64(input, false));
export const base64_decode_url = input => checked(() => decode64(input, true));
export const hex_encode = bytes => Array.from(bytes, n => n.toString(16).padStart(2, "0")).join("");
export const hex_upper = bytes => hex_encode(bytes).toUpperCase();
export const hex_decode = text => checked(() => {
    requireValue(text.length % 2 === 0 && !/[^0-9a-f]/i.test(text), "invalid hexadecimal bytes");
    const result = new Uint8Array(text.length / 2);
    for (let i = 0; i < result.length; ++i) result[i] = parseInt(text.slice(2*i, 2*i+2), 16);
    return result;
});
function radix(base) {
    requireValue(base >= 2n && base <= 36n, "base must be 2..36");
    return Number(base);
}
export const radix_format = base => n => checked(() => n.toString(radix(base)));
export const radix_binary = n => n.toString(2);
export const radix_octal = n => n.toString(8);
export const radix_parse = base => text => checked(() => {
    radix(base);
    requireValue(/^[+-]?[0-9a-z]+$/i.test(text), "expected digits");
    let n = 0n;
    for (const c of text.replace(/^[+-]/, "")) {
        const d = BigInt(parseInt(c, 36));
        requireValue(d < base, "digit outside base");
        n = n * base + d;
    }
    return text.startsWith("-") ? -n : n;
});

// Strict single-record CSV. Embedded line endings require a quoted field.
export const csv_quote = s => '"' + s.replaceAll('"', '""') + '"';
export const csv_format_row = fields => fields.map(csv_quote).join(",");
export const csv_parse_row = s => checked(() => {
    const fields = [];
    let i = 0;
    for (;;) {
        let field = "";
        if (s[i] === '"') {
            ++i;
            for (;;) {
                requireValue(i < s.length, "unterminated quoted field");
                if (s[i++] !== '"') field += s[i-1];
                else if (s[i] === '"') { ++i; field += '"'; }
                else break;
            }
        } else {
            const start = i;
            while (i < s.length && s[i] !== ",") {
                requireValue(!/["\r\n]/.test(s[i]), "unexpected quote or line ending");
                ++i;
            }
            field = s.slice(start, i);
        }
        fields.push(field);
        if (i === s.length) return fields;
        requireValue(s[i++] === ",", "expected comma");
    }
});
export const lines_normalize = s => s.replace(/\r\n?/g, "\n");
export const lines_split = s => lines_normalize(s).split("\n");
export const lines_join = a => a.join("\n");
export const lines_count = s => BigInt(lines_split(s).length);
export const stringext_starts_with = prefix => s => s.startsWith(prefix);
export const stringext_ends_with = suffix => s => s.endsWith(suffix);
export const stringext_replace_all = from => to => s => {
    requireValue(from.length > 0, "empty search string");
    return s.replaceAll(from, () => to);
};
export const stringext_reverse = s => Array.from(s).reverse().join("");
export const stringext_words = s => s.match(/\S+/gu) ?? [];
export const codepoint_valid = n => n >= 0n && n <= 0x10ffffn && (n < 0xd800n || n > 0xdfffn);
export const codepoint_of_string = s => Array.from(s, c => BigInt(c.codePointAt(0)));
export const codepoint_count = s => BigInt(Array.from(s).length);
export const codepoint_to_string = a => checked(() => a.map(n => {
    requireValue(codepoint_valid(n), "invalid Unicode scalar");
    return String.fromCodePoint(Number(n));
}).join(""));

// Match Unicode scalars, including slashes. Backslash quotes the next scalar.
export const glob_escape = s => s.replace(/[?*\\]/g, c => "\\" + c);
export function glob_matches(pattern) {
    const tokens = [];
    let escaped = false;
    for (const c of pattern) {
        if (escaped) { tokens.push(c); escaped = false; }
        else if (c === "\\") escaped = true;
        else tokens.push(c === "*" ? null : c === "?" ? true : c);
    }
    if (escaped) tokens.push("\\");
    return text => {
        const chars = Array.from(text);
        let i = 0, j = 0, star = -1, restart = 0;
        while (i < chars.length) {
            if (tokens[j] === null) { star = j++; restart = i; }
            else if (tokens[j] === true || tokens[j] === chars[i]) { ++i; ++j; }
            else if (star >= 0) { j = star + 1; i = ++restart; }
            else return false;
        }
        while (tokens[j] === null) ++j;
        return j === tokens.length;
    };
}
export const glob_filter = pattern => a => a.filter(glob_matches(pattern));

export const path_absolute = s => s.startsWith("/");
export function path_normalize(s) {
    const parts = [], absolute = path_absolute(s);
    for (const part of s.split("/")) {
        if (!part || part === ".") continue;
        if (part !== "..") parts.push(part);
        else if (parts.length && parts.at(-1) !== "..") parts.pop();
        else if (!absolute) parts.push(part);
    }
    return ((absolute ? "/" : "") + parts.join("/")) || ".";
}
export const path_join = a => b => path_normalize(a && b ? a + "/" + b : a || b);
export const path_basename = s => s.replace(/\/+$/, "").split("/").at(-1);
export function path_dirname(s) {
    const clean = s.replace(/\/+$/, "");
    const i = clean.lastIndexOf("/");
    return i < 0 ? (path_absolute(s) ? "/" : ".") : clean.slice(0, i).replace(/\/+$/, "") || "/";
}
export function path_extension(s) {
    const name = path_basename(s), i = name.lastIndexOf(".");
    return i <= 0 || name === ".." ? "" : name.slice(i);
}
export const querystring_get = key => s => option(new URLSearchParams(s).get(key));
export const querystring_all = key => s => new URLSearchParams(s).getAll(key);
function updateQuery(op, key, value, s) {
    const params = new URLSearchParams(s);
    if (op === "delete") params.delete(key);
    else params[op](key, value);
    return params.toString();
}
export const querystring_set = k => v => s => updateQuery("set", k, v, s);
export const querystring_append = k => v => s => updateQuery("append", k, v, s);
export const querystring_remove = k => s => updateQuery("delete", k, null, s);

function utc(ms) {
    requireValue(ms >= -8640000000000000n && ms <= 8640000000000000n, "date out of range");
    return new Date(Number(ms));
}
export const datetime_iso = ms => checked(() => utc(ms).toISOString());
export const datetime_weekday = ms => checked(() => BigInt(utc(ms).getUTCDay() || 7));
export const datetime_leap_year = y => y % 4n === 0n && (y % 100n !== 0n || y % 400n === 0n);
export const datetime_parse = text => checked(() => {
    const m = /^((?:\d{4}|[+-]\d{6})-\d\d-\d\d)(?:T(\d\d:\d\d:\d\d)(?:\.(\d{1,3}))?Z)?$/.exec(text);
    requireValue(m, "expected ISO date or UTC timestamp");
    const canonical = m[1] + "T" + (m[2] ?? "00:00:00") + "." + (m[3] ?? "").padEnd(3, "0") + "Z";
    const date = new Date(canonical);
    requireValue(date.toISOString() === canonical, "invalid calendar date");
    return BigInt(date.getTime());
});
export const duration_seconds = n => n * 1000n;
export const duration_minutes = n => n * 60000n;
export const duration_hours = n => n * 3600000n;
export const duration_days = n => n * 86400000n;
export function duration_format(ms) {
    const n = ms < 0n ? -ms : ms;
    const pad = (v, width = 2) => String(v).padStart(width, "0");
    return (ms < 0n ? "-" : "") + pad(n / 3600000n) + ":" +
        pad(n / 60000n % 60n) + ":" + pad(n / 1000n % 60n) + "." + pad(n % 1000n, 3);
}
export const duration_parse = s => checked(() => {
    const m = /^(-?)(\d+):([0-5]\d):([0-5]\d)(?:\.(\d{1,3}))?$/.exec(s);
    requireValue(m, "expected [-]HH:MM:SS[.mmm]");
    return (m[1] ? -1n : 1n) * (duration_hours(BigInt(m[2])) + duration_minutes(BigInt(m[3])) +
        duration_seconds(BigInt(m[4])) + BigInt((m[5] ?? "").padEnd(3, "0")));
});

export const statistics_sum = a => a.reduce((sum, x) => sum + x, 0);
export const statistics_mean = a => option(a.length ? statistics_sum(a) / a.length : null);
export function statistics_median(values) {
    const a = values.slice().sort((x, y) => x - y), i = Math.floor(a.length / 2);
    return option(!a.length ? null : a.length % 2 ? a[i] : a[i-1] / 2 + a[i] / 2);
}
export function statistics_variance(a) {
    let count = 0, mean = 0, squares = 0;
    for (const x of a) {
        const delta = x - mean;
        mean += delta / ++count;
        squares += delta * (x - mean);
    }
    return option(count ? squares / count : null);
}
function zipVectors(f) {
    return a => b => checked(() => {
        requireValue(a.length === b.length, "vector length mismatch");
        return f(a,b);
    });
}
export const vector_add = zipVectors((a,b) => a.map((x,i) => x + b[i]));
export const vector_dot = zipVectors((a,b) => a.reduce((sum,x,i) => sum + x * b[i], 0));
export const vector_scale = n => a => a.map(x => n * x);
export const vector_norm = a => a.reduce((length,x) => Math.hypot(length,x), 0);

// Row-major matrices. Bound allocations and multiplication work before converting BigInts.
function shape(rows, cols, a) {
    requireValue(rows > 0n && cols > 0n && rows * cols <= 1048576n, "invalid matrix dimensions");
    if (a) requireValue(BigInt(a.length) === rows * cols, "matrix length mismatch");
    return [Number(rows), Number(cols)];
}
export const matrix_identity = dim => checked(() => {
    const [n] = shape(dim,dim);
    return Array.from({length: n*n}, (_,i) => i % (n+1) === 0 ? 1 : 0);
});
export const matrix_transpose = rows => cols => a => checked(() => {
    const [m,n] = shape(rows,cols,a);
    return a.map((_,i) => a[(i % m) * n + Math.floor(i / m)]);
});
export const matrix_multiply = rows => inner => cols => a => b => checked(() => {
    const [m,k] = shape(rows,inner,a), [,n] = shape(inner,cols,b);
    shape(rows,cols);
    requireValue(rows * inner * cols <= 67108864n, "matrix work limit");
    const out = Array(m*n).fill(0);
    for (let i=0; i<m; ++i)
        for (let j=0; j<k; ++j)
            for (let l=0; l<n; ++l) out[i*n+l] += a[i*k+j] * b[j*n+l];
    return out;
});

// Additional portable numeric and binary algorithms. Every index crossing
// the ML BigInt ABI is checked before Number conversion.
function boundedInt(value, min, max, label) {
    requireValue(typeof value === "bigint" && value >= BigInt(min) && value <= BigInt(max), label);
    return Number(value);
}
const uint8 = v => boundedInt(v, 0, 255, "byte outside 0..255");
export const bytes_equal = a => b => a.length === b.length && a.every((v,i)=>v===b[i]);
export const bytes_compare = a => b => {
    for(let i=0;i<Math.min(a.length,b.length);i++) if(a[i]!==b[i]) return a[i]<b[i]?-1n:1n;
    return a.length===b.length?0n:a.length<b.length?-1n:1n;
};
export const bytes_xor = a => b => checked(() => {
    requireValue(a.length===b.length,"byte length mismatch"); return a.map((v,i)=>v^b[i]);
});
export const bytes_fill = n => byte => checked(() => new Uint8Array(boundedInt(n,0,16777216,"byte allocation limit")).fill(uint8(byte)));
export const bytes_get_u16le = a => offset => checked(() => {
    const i=boundedInt(offset,0,a.length-2,"byte offset"); return BigInt(a[i]|(a[i+1]<<8));
});
export const bytes_get_u32be = a => offset => checked(() => {
    const i=boundedInt(offset,0,a.length-4,"byte offset"); return BigInt(new DataView(a.buffer,a.byteOffset,a.byteLength).getUint32(i,false));
});
export const bytes_u32be = value => checked(() => {
    const a=new Uint8Array(4);new DataView(a.buffer).setUint32(0,boundedInt(value,0,4294967295,"u32 range"),false);return a;
});
export const bits_and = a => b => a&b;
export const bits_or = a => b => a|b;
export const bits_xor = a => b => a^b;
export const bits_not = a => ~a;
export const bits_shift_left = a => n => checked(()=>a<<BigInt(boundedInt(n,0,1000000,"shift limit")));
export const bits_shift_right = a => n => checked(()=>a>>BigInt(boundedInt(n,0,1000000,"shift limit")));
export const bits_mask = width => checked(()=> (1n<<BigInt(boundedInt(width,0,1000000,"bit width limit")))-1n);
export const bits_popcount = n => checked(()=>{
    requireValue(n>=0n,"negative population count");
    let count=0n; while(n){n&=n-1n;count++;}return count;
});
export const bits_test = n => i => checked(()=>Boolean(n & (1n<<BigInt(boundedInt(i,0,1000000,"bit index limit")))));
export const intarray_range = start => stop => checked(()=>{
    const size=boundedInt(stop>start?stop-start:0n,0,1000000,"array size limit");
    return Array.from({length:size},(_,i)=>start+BigInt(i));
});
export const intarray_sorted = a => a.slice().sort((x,y)=>x<y?-1:x>y?1:0);
export const intarray_sum = a => a.reduce((x,y)=>x+y,0n);
export const intarray_min = a => option(a.length?a.reduce((x,y)=>x<y?x:y):null);
export const intarray_max = a => option(a.length?a.reduce((x,y)=>x>y?x:y):null);
export const intarray_unique = a => [...new Set(a)];
export const intarray_binary_search = a => value => {
    let lo=0,hi=a.length;while(lo<hi){const mid=lo+Math.floor((hi-lo)/2);if(a[mid]<value)lo=mid+1;else hi=mid;}
    return option(lo<a.length&&a[lo]===value?BigInt(lo):null);
};
export const stringext_trim = s => s.trim();
export const stringext_repeat = s => n => checked(()=>{
    const count=boundedInt(n,0,1000000,"repeat limit");requireValue(s.length*count<=16777216,"text size limit");return s.repeat(count);
});
export const stringext_split = sep => s => s.split(sep);
export const stringext_join = sep => a => a.join(sep);
export const stringext_index = needle => s => {
    const hay=Array.from(s),sub=Array.from(needle);if(!sub.length)return option(0n);
    outer:for(let i=0;i<=hay.length-sub.length;i++){for(let j=0;j<sub.length;j++)if(hay[i+j]!==sub[j])continue outer;return option(BigInt(i));}
    return option(null);
};
export const stringext_slice = start => stop => s => checked(()=>{
    const a=Array.from(s);const lo=boundedInt(start,0,a.length,"string start"),hi=boundedInt(stop,lo,a.length,"string stop");return a.slice(lo,hi).join("");
});
export const vector_subtract = zipVectors((a,b)=>a.map((x,i)=>x-b[i]));
export const vector_hadamard = zipVectors((a,b)=>a.map((x,i)=>x*b[i]));
export const vector_distance = zipVectors((a,b)=>vector_norm(a.map((x,i)=>x-b[i])));
export const vector_normalize = a => checked(()=>{
    const n=vector_norm(a);requireValue(Number.isFinite(n)&&n>0,"zero or nonfinite vector norm");return a.map(x=>x/n);
});
export const vector_cross = a => b => checked(()=>{
    requireValue(a.length===3&&b.length===3,"cross product requires 3-dimensional vectors");
    return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
});
export const statistics_min = a => option(a.length?a.reduce((x,y)=>Math.min(x,y)):null);
export const statistics_max = a => option(a.length?a.reduce((x,y)=>Math.max(x,y)):null);
export const statistics_stddev = a => {
    const r=statistics_variance(a);return r.tag===-1n?r:option(Math.sqrt(r.payload));
};
export const statistics_quantile = p => a => checked(()=>{
    requireValue(a.length>0&&Number.isFinite(p)&&p>=0&&p<=1,"quantile requires nonempty sample and probability 0..1");
    requireValue(a.every(Number.isFinite),"nonfinite sample");
    const sorted=a.slice().sort((x,y)=>x-y),i=(sorted.length-1)*p,lo=Math.floor(i),hi=Math.ceil(i);
    return sorted[lo]+(sorted[hi]-sorted[lo])*(i-lo);
});
export const matrix_trace = n => a => checked(()=>{
    const d=boundedInt(n,1,4096,"matrix dimension");requireValue(a.length===d*d,"matrix size mismatch");
    let trace=0;for(let i=0;i<d;i++)trace+=a[i*d+i];return trace;
});
export const matrix_add = a => b => checked(()=>{
    requireValue(a.length===b.length,"matrix size mismatch");return a.map((x,i)=>x+b[i]);
});
export const matrix_determinant = n => a => checked(()=>{
    const d=boundedInt(n,1,512,"determinant dimension");requireValue(a.length===d*d&&a.every(Number.isFinite),"invalid matrix");
    const m=a.slice();let determinant=1;
    for(let i=0;i<d;i++){
        let pivot=i;for(let j=i+1;j<d;j++)if(Math.abs(m[j*d+i])>Math.abs(m[pivot*d+i]))pivot=j;
        if(m[pivot*d+i]===0)return 0;
        if(pivot!==i){for(let j=i;j<d;j++)[m[i*d+j],m[pivot*d+j]]=[m[pivot*d+j],m[i*d+j]];determinant=-determinant;}
        const v=m[i*d+i];determinant*=v;
        for(let j=i+1;j<d;j++){const f=m[j*d+i]/v;for(let k=i+1;k<d;k++)m[j*d+k]-=f*m[i*d+k];}
    }
    return determinant;
});
export const crc32 = bytes => {
    let crc=0xffffffff;
    for(const byte of bytes){crc^=byte;for(let i=0;i<8;i++)crc=(crc>>>1)^((crc&1)?0xedb88320:0);}
    return BigInt((crc^0xffffffff)>>>0);
};
export const adler32 = bytes => {
    let a=1,b=0;for(const byte of bytes){a=(a+byte)%65521;b=(b+a)%65521;}
    return BigInt(b)*65536n+BigInt(a);
};
