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
export const sexpr_parse = text => checked(() => sexprFormat(readSexpr(text)));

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

export const unicode_nfd = s => s.normalize("NFD");
export const unicode_nfkc = s => s.normalize("NFKC");
export const unicode_nfkd = s => s.normalize("NFKD");
export const unicode_graphemes = s => Array.from(new Intl.Segmenter(undefined,{granularity:"grapheme"}).segment(s),x=>x.segment);
export const json_null = () => "null";
export const json_float = n => checked(()=>JSON.stringify(jsonNumber(n)));
export const json_as_float = s => { const v=JSON.parse(s);return option(typeof v==="number"?v:undefined); };
export const json_is_null = s => JSON.parse(s)===null;
export const json_items = s => { const v=JSON.parse(s);return option(Array.isArray(v)?v.map(x=>JSON.stringify(x)):undefined); };
export const json_keys = s => { const v=JSON.parse(s);return option(v!==null&&typeof v==="object"&&!Array.isArray(v)?Object.keys(v):undefined); };
export const json_pretty = s => JSON.stringify(JSON.parse(s),null,2);
export const json_at = s => i => {
    const v=JSON.parse(s);return option(Array.isArray(v)&&i>=0n&&i<BigInt(v.length)?JSON.stringify(v[Number(i)]):undefined);
};
export const regex_test = pattern => flags => text => checked(()=>new RegExp(pattern,flags).test(text));
export const regex_match = pattern => flags => text => checked(()=>{
    const m=new RegExp(pattern,flags.replaceAll("g","")).exec(text);return option(m?Array.from(m,x=>x??""):undefined);
});
export const regex_find_all = pattern => flags => text => checked(()=>{
    const f=flags.includes("g")?flags:flags+"g";return Array.from(text.matchAll(new RegExp(pattern,f)),x=>x[0]);
});
export const regex_replace = pattern => flags => replacement => text => checked(()=>text.replace(new RegExp(pattern,flags),()=>replacement));
export const regex_split = pattern => flags => text => checked(()=>text.split(new RegExp(pattern,flags)).map(x=>x??""));
export const regex_escape = s => s.replace(/[.*+?^${}()|[\]\\]/g,"\\$&");
export const uuid_v4 = () => globalThis.crypto.randomUUID();
export const uuid_valid = s => /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i.test(s);
export const uuid_parse = s => checked(()=>{
    if(!uuid_valid(s))throw new Error("invalid UUID");const t=s.replaceAll("-","");return Uint8Array.from(t.match(/../g),x=>parseInt(x,16));
});
export const uuid_format = bytes => checked(()=>{
    if(bytes.length!==16)throw new Error("UUID requires 16 bytes");const s=hex(bytes);
    return [s.slice(0,8),s.slice(8,12),s.slice(12,16),s.slice(16,20),s.slice(20)].join("-");
});
export const uuid_version = s => checked(()=>{if(!uuid_valid(s))throw new Error("invalid UUID");return BigInt(parseInt(s[14],16));});
export const crypto_sha512 = async data => new Uint8Array(await globalThis.crypto.subtle.digest("SHA-512",data));
export const crypto_hmac256 = key => async data => {
    const k=await globalThis.crypto.subtle.importKey("raw",key,{name:"HMAC",hash:"SHA-256"},false,["sign"]);
    return new Uint8Array(await globalThis.crypto.subtle.sign("HMAC",k,data));
};
export const crypto_equal = a => b => {
    // No constant-time guarantee from the ECMAScript engine.
    let d=a.length^b.length;for(let i=0;i<Math.max(a.length,b.length);i++)d|=(a[i]??0)^(b[i]??0);return d===0;
};
export const url_scheme = s => checked(()=>new URL(s).protocol.slice(0,-1));
export const url_host = s => checked(()=>new URL(s).hostname);
export const url_path = s => checked(()=>new URL(s).pathname);
export const url_query = s => checked(()=>new URL(s).search.slice(1));
export const url_fragment = s => checked(()=>new URL(s).hash.slice(1));
export const float_parse = s => checked(()=>{
    if(!/^[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?$/.test(s)||!Number.isFinite(Number(s)))throw new Error("invalid finite float");
    return Number(s);
});
export const math_log = Math.log;
export const math_exp = Math.exp;
export const math_pow = x => y => Math.pow(x,y);
export const math_atan2 = y => x => Math.atan2(y,x);
export const math_abs = Math.abs;
export const math_is_finite = Number.isFinite;
export const math_is_nan = Number.isNaN;
export const math_ceil = Math.ceil;
export const math_round = Math.round;
export const math_pi = () => Math.PI;
export const math_e = () => Math.E;
export const sleep_until = async timestamp => {
    await delay(timestamp<=BigInt(Date.now())?0n:timestamp-BigInt(Date.now()));
};
export const fiber_all_text = tasks => Promise.all(tasks);
export const fiber_race_text = tasks => tasks.length?Promise.race(tasks):Promise.reject(new Error("empty promise race"));
export const rpc_call = url => method => params => async id => {
    try {
        if(id < -9007199254740991n || id > 9007199254740991n)throw new Error("JSON-RPC ID outside safe range");
        const p=JSON.parse(params);
        if(!Array.isArray(p)&&(p===null||typeof p!=="object"))throw new Error("JSON-RPC params must be array or object");
        if(!method||method.startsWith("rpc."))throw new Error("invalid JSON-RPC method");
        const raw=await fetch_post_json(url)(JSON.stringify({jsonrpc:"2.0",method,params:p,id:Number(id)}));
        const r=JSON.parse(raw);
        if(r===null||typeof r!=="object"||r.jsonrpc!=="2.0"||r.id!==Number(id)||Object.hasOwn(r,"result")===Object.hasOwn(r,"error"))throw new Error("invalid JSON-RPC response");
        if(Object.hasOwn(r,"error"))throw new Error("JSON-RPC error: "+JSON.stringify(r.error));
        return {tag:-3n,payload:JSON.stringify(r.result)};
    } catch(e) {return {tag:-4n,payload:String(e.message??e)};}
};

function readSexpr(text, many=false) {
    if(text.length>16777216)throw new Error("S-expression input limit");
    let i=0, nodes=0;
    function space(){while(i<text.length){if(/\s/u.test(text[i]))i++;else if(text[i]===";"){while(i<text.length&&text[i]!=="\n")i++;}else break;}}
    function read(depth){
        if(depth>256||++nodes>100000)throw new Error("S-expression limit");
        space();const c=text[i];
        if(c===undefined||c===")")throw new Error("unexpected end or closing parenthesis");
        if(c==="("){i++;const values=[];space();while(text[i]!==")"){values.push(read(depth+1));space();}i++;return values;}
        if(c==='"'){const start=i++;while(i<text.length){if(text[i]==="\\"){i+=2;continue;}if(text[i++]==='"')return {quoted:JSON.parse(text.slice(start,i))};}throw new Error("unterminated quoted atom");}
        const start=i;while(i<text.length&&!/[\s();"]/u.test(text[i]))i++;
        if(start===i)throw new Error("invalid atom");return {atom:text.slice(start,i)};
    }
    const forms=[];space();while(i<text.length){forms.push(read(0));space();}
    if(!many&&forms.length!==1)throw new Error("expected one S-expression");
    return many?forms:forms[0];
}
function sexprFormat(v){return Array.isArray(v)?"("+v.map(sexprFormat).join(" ")+")":Object.hasOwn(v,"quoted")?JSON.stringify(v.quoted):v.atom;}
export const sexpr_many = s => checked(()=>readSexpr(s,true).map(sexprFormat));
export const sexpr_children = s => checked(()=>{const tree=readSexpr(s);if(!Array.isArray(tree))throw new Error("expected S-expression list");return tree.map(sexprFormat);});
export const sexpr_atom_value = s => checked(()=>{const tree=readSexpr(s);if(Array.isArray(tree))throw new Error("expected S-expression atom");return tree.quoted??tree.atom;});
export const sexpr_atom = s => JSON.stringify(s);
export const sexpr_list = a => checked(()=>sexprFormat(a.map(s=>readSexpr(s))));

// Bounded structured configuration subset shared by TOML and YAML. Reject
// unsupported grammar, duplicate keys and unsafe integers instead of
// pretending to implement the full standards.
function configComment(line) {
    let quote="",escaped=false;
    for(let i=0;i<line.length;i++){
        const c=line[i];
        if(quote){if(escaped)escaped=false;else if(c==="\\"&&quote==='"')escaped=true;else if(c===quote)quote="";}
        else if(c==='"'||c==="'")quote=c;
        else if(c==="#"&&(i===0||/\s/.test(line[i-1])))return line.slice(0,i);
    }
    return line;
}
function configValue(text,yaml,depth=0){
    if(depth>64)throw new Error("configuration nesting limit");
    text=text.trim();
    if(text.startsWith("[")){
        if(!text.endsWith("]"))throw new Error("unterminated array");
        const inner=text.slice(1,-1);if(!inner.trim())return [];
        let quote="",escaped=false,nesting=0,start=0;const out=[];
        for(let i=0;i<inner.length;i++){
            const c=inner[i];
            if(quote){if(escaped)escaped=false;else if(c==="\\"&&quote==='"')escaped=true;else if(c===quote)quote="";}
            else if(c==='"'||c==="'")quote=c;
            else if(c==="[")nesting++;
            else if(c==="]")nesting--;
            else if(c===","&&nesting===0){out.push(configValue(inner.slice(start,i),yaml,depth+1));start=i+1;}
        }
        if(quote||nesting!==0)throw new Error("invalid array");
        if(inner.slice(start).trim())out.push(configValue(inner.slice(start),yaml,depth+1));
        else if(yaml)throw new Error("empty array item");
        return out;
    }
    if(/^"(?:[^"\\\u0000-\u001f]|\\["\\/bfnrt]|\\u[0-9a-fA-F]{4})*"$/.test(text))return JSON.parse(text);
    if(/^'[^'\r\n]*'$/.test(text))return text.slice(1,-1);
    if(text==="true"||text==="false")return text==="true";
    if(yaml&&(text==="null"||text==="~"))return null;
    if(/^[+-]?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?$/.test(text))return jsonNumber(Number(text));
    if(yaml&&/^[A-Za-z0-9_][A-Za-z0-9_ ./-]*$/.test(text))return text;
    throw new Error("unsupported configuration scalar: "+text.slice(0,80));
}
function configPut(object,key,value){if(Object.hasOwn(object,key))throw new Error("duplicate key: "+key);object[key]=value;}
function configPath(object,keys,create=true){
    for(const key of keys){
        if(!Object.hasOwn(object,key)){
            if(!create)throw new Error("missing table "+key);
            object[key]=Object.create(null);
        }
        object=object[key];
        if(object===null||typeof object!=="object"||Array.isArray(object))throw new Error("table conflicts with scalar");
    }
    return object;
}
const configKey=/^[A-Za-z_][A-Za-z0-9_-]*$/;
export const toml_parse = text => checked(()=>{
    if(text.length>16777216)throw new Error("configuration input limit");
    const root=Object.create(null),declared=new Set();let current=root;
    for(const [i,raw] of text.split(/\r?\n/).entries()){
        const line=configComment(raw).trim();if(!line)continue;
        if(line.startsWith("[")){
            if(!/^\[[A-Za-z_][A-Za-z0-9_.-]*\]$/.test(line))throw new Error("unsupported table at line "+(i+1));
            const name=line.slice(1,-1),keys=name.split(".");
            if(!keys.every(k=>configKey.test(k))||keys.length>64||declared.has(name))throw new Error("invalid or duplicate table "+name);
            current=configPath(root,keys);declared.add(name);
        }else{
            const m=/^([A-Za-z_][A-Za-z0-9_.-]*)\s*=\s*(.+)$/.exec(line);
            if(!m)throw new Error("invalid assignment at line "+(i+1));
            const keys=m[1].split(".");if(!keys.every(k=>configKey.test(k))||keys.length>64)throw new Error("invalid key");
            configPut(configPath(current,keys.slice(0,-1)),keys.at(-1),configValue(m[2],false));
        }
    }
    return JSON.stringify(root);
});
export const yaml_parse = text => checked(()=>{
    if(text.length>16777216)throw new Error("configuration input limit");
    const lines=[];
    for(const [i,raw] of text.split(/\r?\n/).entries()){
        if(/^ *\t/.test(raw))throw new Error("tab indentation at line "+(i+1));
        const line=configComment(raw).trimEnd();if(!line.trim())continue;
        const indent=line.length-line.trimStart().length;
        lines.push({indent,text:line.trimStart(),line:i+1});
    }
    let i=0;
    function block(indent,depth){
        if(depth>64)throw new Error("configuration nesting limit");
        const array=lines[i].text.startsWith("- ")||lines[i].text==="-",result=array?[]:Object.create(null);
        while(i<lines.length&&lines[i].indent===indent){
            const row=lines[i++];let key,raw;
            if(array){if(row.text!=="-"&&!row.text.startsWith("- "))throw new Error("mixed list and map at line "+row.line);raw=row.text.slice(1).trim();}
            else{const m=/^([A-Za-z_][A-Za-z0-9_-]*)\s*:(?:\s+(.*)|$)/.exec(row.text);if(!m)throw new Error("invalid mapping at line "+row.line);key=m[1];raw=m[2]??"";}
            let value;
            if(raw){value=configValue(raw,true);if(i<lines.length&&lines[i].indent>indent)throw new Error("unexpected nested scalar");}
            else if(i<lines.length&&lines[i].indent>indent)value=block(lines[i].indent,depth+1);
            else value=null;
            if(array)result.push(value);else configPut(result,key,value);
        }
        return result;
    }
    if(!lines.length)return "{}";
    if(lines[0].indent!==0)throw new Error("initial indentation");
    const doc=block(0,0);if(i!==lines.length)throw new Error("inconsistent indentation at line "+lines[i].line);
    return JSON.stringify(doc);
});
