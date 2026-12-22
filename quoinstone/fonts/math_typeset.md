# Opt-in OpenType MATH bridge

`math_typeset.h` bridges a semantic `postscript::math::Formula` and the
existing `Box`/`Measure` contract to selected OpenType MATH constants.
`read_font` obtains constants and units-per-em from the same SFNT/TTC face;
errors leave both outputs unchanged. Font bytes need only remain alive during
the read. The caller must ensure that the measurement callback shapes the
**same face**, including style and collection face index.

The bridge handles atoms, rows, fractions and sub/superscripts. It uses font
script scales, fraction axis/rule/gaps/shifts (including display variants),
and script shift/drop/gap constants. It deliberately throws for radicals,
roots, stacks and fenced expressions. Spacing and horizontal padding remain
heuristics; cramped styles, full OpenType script positioning, glyph italics
correction, math kerns, variants, assemblies, and device/variation adjustments
are not implemented. This is not a complete OpenType math layout engine.

Principal integration, if opting into this subset:

1. Add `fonts/math_font.cpp` and `fonts/math_typeset.cpp` to the same target as
   layout; link the existing millstone SFNT/typecore implementation. Add
   `fonts/math_typeset_test.cpp` as an isolated test.
2. Select an explicit math font and face, read its bytes with a bounded file
   loader, call `read_font`, check every result and cache by face. Do not mix
   constants from one face with glyphs shaped from another.
3. In `document/layout.cpp` replace the `qm::typeset(...)` call with
   `quotex::math_font::typeset(*s.math, s.style.size, measure, constants, upem)`.
   Update the leaf shaper to consistently use the selected math face for both
   measurements and final marks; the existing regular/italic font selection
   otherwise breaks the same-face contract. Preserve the formula's display flag.
4. Choose an explicit policy for missing/unsupported MATH and unsupported
   constructs. This bridge throws for unsupported constructs; do not silently
   use its output as if it supported them. Do not replace the default path
   without accounting for radicals/fences or the existing document tests.

The tests use a synthetic MATH+head face and check that its values change actual
fraction/script geometry, display placement, face errors, and unsupported
behavior. With an optional font filename they also read and typeset from a real
MATH font. They do not establish whole-document integration or font rendering.

Standalone test from the repository root (omit the last argument to skip the
optional real font):

```sh
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I millstone/kernels -c quoinstone/fonts/math_typeset_test_kernels.c -o /tmp/opencode/math-typeset-kernels.o
c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -I millstone/kernels -I quoinstone/postscript/include quoinstone/fonts/math_font.cpp quoinstone/fonts/math_typeset.cpp quoinstone/fonts/math_typeset_test.cpp quoinstone/postscript/src/math.cpp /tmp/opencode/math-typeset-kernels.o -o /tmp/opencode/math-typeset-test
/tmp/opencode/math-typeset-test /usr/share/fonts/noto/NotoSansMath-Regular.ttf
```
