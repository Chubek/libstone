// Stage 2 primitive operations used through typed functional-v1 imports.
const digits = text => text.replace(/_/g, "");

export const parse_int = text => BigInt(digits(text));
export const parse_float = text => Number(digits(text));
export const float_of_int = value => Number(value);
export const int_of_float = value => BigInt(Math.trunc(value));
export const float_add = left => right => left + right;
export const float_sub = left => right => left - right;
export const float_mul = left => right => left * right;
export const float_div = left => right => left / right;
export const concat_string = left => right => left + right;

const escapes = {
    "\\": "\\", '"': '"', "'": "'", n: "\n", r: "\r", t: "\t", "0": "\0",
};

function decode(text, start) {
    let result = "";
    for (let i = start; i < text.length - 1; ++i) {
        const char = text[i];
        if (char !== "\\") {
            result += char;
            continue;
        }
        const escape = text[++i];
        if (escape === "x") {
            result += String.fromCharCode(parseInt(text.slice(i + 1, i + 3), 16));
            i += 2;
        } else if (escape === "u") {
            const end = text.indexOf("}", i + 2);
            result += String.fromCodePoint(parseInt(text.slice(i + 2, end), 16));
            i = end;
        } else {
            result += escapes[escape];
        }
    }
    return result;
}

export const parse_string = text => decode(text, 1);
export const parse_char = text => decode(text, 1);
export const parse_bytes = text => Uint8Array.from(decode(text, 2), char => char.charCodeAt(0));

// Aggregates are opaque to functional-v1. The source checker gives each
// construction, observation, and mutation a concrete import signature.
export const data_empty = () => [];
export const data_push = target => value => {
    target.push(value);
    return target;
};
export const data_slot = target => index => target[index];
export const data_concat = left => right => {
    for (const item of right) left.push(item);
    return left;
};
export const record_empty = () => Object.create(null);
export const record_put = target => field => value => {
    target[field] = value;
    return target;
};
export const record_get = target => field => target[field];
export const record_merge = left => right => Object.assign(left, right);

export const list_nil = () => null;
export const list_cons = head => tail => ({head, tail});
export const list_empty = list => list === null;
export const list_head = list => list.head;
export const list_tail = list => list.tail;

export const variant_make = tag => payload => ({tag, payload});
export const variant_tag = variant => variant.tag;
export const variant_payload = variant => variant.payload;
export const match_fail = () => {
    throw new TypeError("JyML pattern did not match");
};

export const ref = value => ({value});
export const ref_get = cell => cell.value;
export const ref_set = cell => value => {
    cell.value = value;
};

export const string_equal = a => b => a === b;
export const char_equal = string_equal;
export const float_equal = a => b => a === b;
export const bytes_equal = a => b =>
    a.length === b.length && a.every((byte, index) => byte === b[index]);

export const list_fold_left = step => initial => list => {
    let result = initial;
    for (let cell = list; cell !== null; cell = cell.tail) {
        result = step(result)(cell.head);
    }
    return result;
};

export const list_reverse = list =>
    list_fold_left(result => value => list_cons(value)(result))(null)(list);

export const list_map = fn => list => {
    const reversed = list_fold_left(result => value => list_cons(fn(value))(result))(null)(list);
    return list_reverse(reversed);
};

export const list_length = list => list_fold_left(count => () => count + 1n)(0n)(list);
export const list_append = left => right =>
    list_fold_left(result => value => list_cons(value)(result))(right)(list_reverse(left));

function checkedIndex(index, length, allowEnd = false) {
    if (index < 0n || index > BigInt(length) || (!allowEnd && index === BigInt(length))) {
        throw new RangeError("JyML collection index out of bounds");
    }
    return Number(index);
}

export const array_length = array => BigInt(array.length);
export const array_get = array => index => array[checkedIndex(index, array.length)];
export const array_set = array => index => value => {
    array[checkedIndex(index, array.length)] = value;
};

export const string_length = text => BigInt(Array.from(text).length);
export const string_get = text => index => array_get(Array.from(text))(index);
export const string_concat = concat_string;
export const string_slice = text => start => end => {
    const scalars = Array.from(text);
    const first = checkedIndex(start, scalars.length, true);
    const last = checkedIndex(end, scalars.length, true);
    if (first > last) throw new RangeError("JyML string slice ends before it starts");
    return scalars.slice(first, last).join("");
};
