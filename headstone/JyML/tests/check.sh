set -eu
c=build/jymlc
$c --check examples/answer.jyml
$c examples/answer.jyml -o build/answer.mjs
$c --emit-amir examples/answer.jyml -o build/answer.json
PYTHONPATH=../../cornerstone/Amalgam8/SDK python3 -m am8sdk adapt -t JavaScript build/answer.json > build/replayed.mjs
cmp build/answer.mjs build/replayed.mjs
node --input-type=module -e '
import {answer, ready} from "./build/answer.mjs"
if (answer !== 42n || ready !== true) throw Error("wrong result")'
for bad in 'let x = (' 'let x = nope' 'let x = true + 1' 'let x = 1 let x = 2' 'let x = 1 @'; do
    echo "$bad" > build/bad.jyml
    if $c build/bad.jyml -o build/answer.mjs 2>build/error; then exit 1; fi
    grep -q 'bad.jyml:' build/error
    cmp build/answer.mjs build/replayed.mjs
done
echo 'JyML bootstrap tests passed'
