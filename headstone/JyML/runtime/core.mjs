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
