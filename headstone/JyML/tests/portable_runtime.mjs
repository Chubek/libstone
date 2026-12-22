import assert from "node:assert/strict";
import * as p from "../runtime/portable.mjs";
const ok = r => { assert.equal(r.tag, -3n, String(r.payload)); return r.payload; };
const fail = r => { assert.equal(r.tag, -4n); assert.equal(typeof r.payload, "string"); };
const some = r => { assert.equal(r.tag, -2n); return r.payload; };
const none = r => assert.equal(r.tag, -1n);

for (const n of [0,1,2,3,255,256,65537]) {
    const bytes = Uint8Array.from({length:n}, (_,i) => i % 256);
    assert.deepEqual(ok(p.base64_decode(p.base64_encode(bytes))), bytes);
    assert.deepEqual(ok(p.base64_decode_url(p.base64_encode_url(bytes))), bytes);
    assert.deepEqual(ok(p.hex_decode(p.hex_upper(bytes))), bytes);
}
for (const s of ["A"," YQ==","YQ","YR==","YQ==="]) fail(p.base64_decode(s));
fail(p.base64_decode_url("YQ=="));
fail(p.hex_decode("123"));
fail(p.hex_decode("00xy"));
for (let base = 2n; base <= 36n; base++) {
    const n = -(2n ** 128n) + 1n;
    assert.equal(ok(p.radix_parse(base)(ok(p.radix_format(base)(n)))),n);
}
fail(p.radix_parse(2n)("102"));
fail(p.radix_format(37n)(1n));
const row = ["","a,b",'a"b',"\r\n","سلام",""];
assert.deepEqual(ok(p.csv_parse_row(p.csv_format_row(row))),row);
assert.deepEqual(ok(p.csv_parse_row("a,,")),["a","",""]);
for (const s of ['"bad','x"','"x"z',"x\ny"]) fail(p.csv_parse_row(s));
assert.deepEqual(p.lines_split("a\rb\r\nc\n"),["a","b","c",""]);
assert.equal(p.stringext_replace_all("a")("$&")("a a"),"$& $&");
assert.deepEqual(p.stringext_words("  a\tb  "),["a","b"]);
assert.equal(p.codepoint_count("🙂a"),2n);
for (const n of [-1n,0xd800n,0xdfffn,0x110000n]) fail(p.codepoint_to_string([n]));
assert.deepEqual(p.glob_filter("*.?")(["x.js","a.b","q.🙂"]),["a.b","q.🙂"]);
assert.equal(p.glob_matches("a*b*c")("axybzc"),true);
assert.equal(p.glob_matches(p.glob_escape("a?*\\"))("a?*\\"),true);
assert.equal(p.path_normalize("../../a/../b"),"../../b");
assert.equal(p.path_join("/a")("../b"),"/b");
assert.equal(p.path_dirname("/a/"),"/");
assert.equal(p.path_basename("/a/b/"),"b");
assert.deepEqual(p.querystring_all("a")(p.querystring_append("a")("2")("a=1")),["1","2"]);
none(p.querystring_get("a")(p.querystring_remove("a")("a=1")));
assert.equal(some(p.querystring_get("a")("a=")),"");
assert.equal(ok(p.datetime_weekday(0n)),4n);
assert.equal(ok(p.datetime_parse("2000-02-29")),951782400000n);
fail(p.datetime_parse("1900-02-29"));
fail(p.datetime_parse("2024-01-01T00:00:00"));
fail(p.datetime_iso(8640000000000001n));
for (const n of [-8640000000000000n,-1n,0n,8640000000000000n])
    assert.equal(ok(p.datetime_parse(ok(p.datetime_iso(n)))),n);
fail(p.duration_parse("01:60:00"));
assert.equal(ok(p.duration_parse("24:00:00.1")),p.duration_days(1n)+100n);
for (const stat of [p.statistics_median,p.statistics_mean,p.statistics_variance]) none(stat([]));
const values = [4,1,3,2];
assert.equal(some(p.statistics_median(values)),2.5);
assert.equal(some(p.statistics_variance(values)),1.25);
assert.deepEqual(values,[4,1,3,2]);
fail(p.vector_dot([1])([]));
assert.deepEqual(ok(p.vector_add([1,2])([3,4])),[4,6]);
assert.equal(p.vector_norm([3,4]),5);
assert.deepEqual(p.vector_scale(2)([1,2]),[2,4]);
assert.deepEqual(ok(p.matrix_identity(2n)),[1,0,0,1]);
assert.deepEqual(ok(p.matrix_transpose(2n)(3n)([1,2,3,4,5,6])),[1,4,2,5,3,6]);
assert.deepEqual(ok(p.matrix_multiply(2n)(2n)(2n)([1,2,3,4])([5,6,7,8])),[19,22,43,50]);
fail(p.matrix_identity(1n << 60n));
fail(p.matrix_transpose(2n)(3n)([1]));
fail(p.matrix_multiply(0n)(1n)(2n)([])([]));
console.log("Portable stdlib runtime tests passed");
