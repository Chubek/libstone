#ifndef MULIB_SENTENCEPIECE_H
#define MULIB_SENTENCEPIECE_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_sentencepiece_run: segment text with a request-supplied unigram (or BPE)
 * sentence-piece inventory and return piece ids.
 * Request (JSON object):
 *   model: required, path to JSON or an inline object with model_type
 *     "unigram" (default) or "bpe"; pieces: list of {"piece":str,"score":float}
 *     (log-probability) OR vocab: list[str] plus scores: list[float]; optional
 *     unk_id (default 0), bos_id/eos_id (default -1 = absent), unk_penalty
 *     (default min(score)-10) and, for bpe, merges: list of "A B" strings.
 *     Piece id is its index in the list; file cap 1048576 bytes.
 *   text: str, required, <=8192 code points before normalization.
 *   params (object, optional; options may also be top-level):
 *     mode: "ids" (default), "pieces", "nbest", "detail".
 *     normalize: NFKC (default), NFC/NFD/NFKD, "none". lowercase: bool
 *       (default false). add_bos/add_eos: bool (default false), require ids.
 *     nbest_size: int 1..8 (default 1); used by "nbest" and "detail".
 * Response: "ids" -> list[int] (baseline shape); "pieces" -> list[str];
 *   "nbest" -> list of {ids, pieces, score} of length <= nbest_size;
 *   "detail" -> {ids, pieces, score, normalized, model_type, normalize,
 *   lowercase, unk_id, unk_penalty, nbest_size, alternatives}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No sentencepiece.
 * Algorithm: normalize (default NFKC), optionally lowercase, collapse whitespace
 *   runs, replace each with U+2581 and prefix U+2581. Unigram: Viterbi over the
 *   prefix-indexed piece inventory maximizing sum of supplied log scores, with a
 *   one-code-point unknown fallback scored unk_penalty; ties keep the first path
 *   in lexicographic id order. "nbest" keeps up to N best paths per position.
 *   BPE variant applies the supplied merge ranks to each U+2581-delimited word
 *   separately, lowest rank first, and maps resulting pieces to ids. Complexity
 *   O(n*N*C) for unigram (n <= 8193 chars, N <= 8 paths, C = pieces sharing the
 *   current first character), O(n^2) worst for BPE merges; caps: 16384 pieces,
 *   64 chars/piece, 2e6 DP transitions, 8192 normalized chars. Deterministic:
 *   sorted candidates, stable ties, no RNG (no sampling, hence no seed).
 * Simplifications: NOT SentencePieceProcessor. No .model protobuf, trainer,
 *   normalizer rule TSV, self-test samples, vocabulary restriction, byte fallback,
 *   user_defined/control symbols beyond explicit bos/eos ids, or whitespace
 *   escaping beyond U+2581. Unigram uses a plain Viterbi decode: no lattice
 *   sampling / subword regularization (negative nbest_size is unsupported), and
 *   the unknown score is min(score)-10 per code point rather than the reference
 *   unk_score derived from the trainer's meta_piece. The BPE variant is a merge
 *   table applied per word, not SentencePiece's BPE model with its own
 *   normalization and unk surface. Only the baseline request names and
 *   list[int] response shape are preserved; no claim of id equivalence.
 */
static inline int mulib_sentencepiece_run(int input, int output)
{
    if (input < 3 || output < 3 || input == output) return EINVAL;
    static char program_0[] =
        "import io, json, sys, math, unicodedata, re, os\n"

        "from collections import Counter\n"

        "\n"

        "CAP_CHARS = 65536\n"

        "\n"

        "class _Bad(Exception):\n"

        "    pass\n"

        "\n"

        "def _fail(msg):\n"

        "    raise _Bad(str(msg))\n"

        "\n"

        "def _plain(x):\n"

        "    if isinstance(x, (list, tuple)):\n"

        "        return [_plain(v) for v in x]\n"

        "    if isinstance(x, dict):\n"

        "        return {str(k): _plain(v) for k, v in x.items()}\n"

        "    if isinstance(x, float):\n"

        "        if not math.isfinite(x):\n"

        "            _fail(\"non-finite result\")\n"

        "        return float(x)\n"

        "    if isinstance(x, (int, str, bool)) or x is None:\n"

        "        return x\n"

        "    _fail(\"non-serializable result\")\n"

        "\n"

        "def _write(obj):\n"

        "    buf = io.StringIO()\n"

        "    json.dump(_plain(obj), buf, allow_nan=False, sort_keys=True,\n"

        "              separators=(\",\", \":\"), default=lambda x: x.item())\n"

        "    sys.stdout.write(buf.getvalue())\n"

        "    sys.stdout.flush()\n"

        "\n"

        "def _root(r):\n"

        "    p = r.get(\"params\", {})\n"

        "    if p is None:\n"

        "        p = {}\n"

        "    if not isinstance(p, dict):\n"

        "        _fail(\"params must be an object\")\n"

        "    return p\n"

        "\n"

        "def _opt(r, name, default=None):\n"

        "    p = _root(r)\n"

        "    if name in p:\n"

        "        return p[name]\n"

        "    return r.get(name, default)\n"

        "\n"

        "def _str(x, what, lo=0, hi=CAP_CHARS):\n"

        "    if not isinstance(x, str):\n"

        "        _fail(what + \" must be a string\")\n"

        "    if len(x) < lo or len(x) > hi:\n"

        "        _fail(what + \" length out of range\")\n"

        "    return x\n"

        "\n"

        "def _int(x, what, lo, hi):\n"

        "    if isinstance(x, bool) or not isinstance(x, int):\n"

        "        _fail(what + \" must be an integer\")\n"

        "    if x < lo or x > hi:\n"

        "        _fail(what + \" out of range\")\n"

        "    return x\n"

        "\n"

        "def _num(x, what, lo, hi):\n"

        "    if isinstance(x, bool) or not isinstance(x, (int, float)):\n"

        "        _fail(what + \" must be a number\")\n"

        "    x = float(x)\n"

        "    if not math.isfinite(x) or x < lo or x > hi:\n"

        "        _fail(what + \" out of range\")\n"

        "    return x\n"

        "\n"

        "def _bool(x, what):\n"

        "    if not isinstance(x, bool):\n"

        "        _fail(what + \" must be a boolean\")\n"

        "    return x\n"

        "\n"

        "def _list(x, what, lo=0, hi=100000):\n"

        "    if not isinstance(x, list):\n"

        "        _fail(what + \" must be a list\")\n"

        "    if len(x) < lo or len(x) > hi:\n"

        "        _fail(what + \" length out of range\")\n"

        "    return x\n"

        "\n"

        "def _dict(x, what):\n"

        "    if not isinstance(x, dict):\n"

        "        _fail(what + \" must be an object\")\n"

        "    return x\n"

        "\n"

        "def _enum(x, what, choices):\n"

        "    if not isinstance(x, str) or x not in choices:\n"

        "        _fail(what + \" must be one of \" + \"/\".join(sorted(choices)))\n"

        "    return x\n"

        "\n"

        "def _norm_form(x):\n"

        "    f = _enum(x, \"normalize\", (\"none\", \"NFC\", \"NFD\", \"NFKC\", \"NFKD\",\n"

        "                              \"nfc\", \"nfd\", \"nfkc\", \"nfkd\"))\n"

        "    return \"none\" if f == \"none\" else f.upper()\n"

        "\n"

        "def _apply_norm(s, form):\n"

        "    return unicodedata.normalize(form, s) if form != \"none\" else s\n"

        "\n"

        "def _check_text(s, what, cap=CAP_CHARS):\n"

        "    _str(s, what, 0, cap)\n"

        "    try:\n"

        "        s.encode(\"utf-8\")\n"

        "    except UnicodeEncodeError:\n"

        "        _fail(what + \" contains unpaired surrogates\")\n"

        "    return s\n"

        "\n"

        "def _tokens(s, kind):\n"

        "    if kind == \"word\":\n"

        "        return re.findall(r\"\\w+|[^\\w\\s]\", s)\n"

        "    if kind == \"whitespace\":\n"

        "        return s.split()\n"

        "    if kind == \"characters\":\n"

        "        return [c for c in s if not c.isspace()]\n"

        "    _fail(\"unknown pre_tokenizer\")\n"

        "\n"

        "def _read_model(r, key=\"model\", cap=1048576):\n"

        "    m = r.get(key)\n"

        "    if m is None:\n"

        "        _fail(key + \" is required\")\n"

        "    if isinstance(m, str):\n"

        "        try:\n"

        "            if os.stat(m).st_size > cap:\n"

        "                _fail(key + \" file too large\")\n"

        "            with open(m, \"r\", encoding=\"utf-8\") as f:\n";
    static char program_1[] =
        "                data = f.read(cap + 1)\n"

        "        except OSError:\n"

        "            _fail(\"cannot read \" + key)\n"

        "        if len(data) > cap:\n"

        "            _fail(key + \" file too large\")\n"

        "        try:\n"

        "            m = json.loads(data)\n"

        "        except Exception:\n"

        "            _fail(key + \" is not valid JSON\")\n"

        "    elif isinstance(m, dict):\n"

        "        if len(json.dumps(m)) > cap:\n"

        "            _fail(key + \" object too large\")\n"

        "    else:\n"

        "        _fail(key + \" must be a path or an object\")\n"

        "    return m\n"

        "\n"

        "MAX_CHARS = 8192\n"

        "MAX_PIECES = 16384\n"

        "MAX_PIECE_LEN = 64\n"

        "MAX_NBEST = 8\n"

        "MAX_TRANSITIONS = 2000000\n"

        "MARK = \"\\u2581\"\n"

        "\n"

        "def _sp_model(r):\n"

        "    m = _read_model(r)\n"

        "    if not isinstance(m, dict):\n"

        "        _fail(\"model must be an object\")\n"

        "    typ = _enum(m.get(\"model_type\", \"unigram\"), \"model_type\", (\"unigram\", \"bpe\"))\n"

        "    raw = m.get(\"pieces\", m.get(\"vocab\"))\n"

        "    if raw is None:\n"

        "        _fail(\"model needs pieces or vocab\")\n"

        "    _list(raw, \"pieces\", 1, MAX_PIECES)\n"

        "    scores = m.get(\"scores\")\n"

        "    if scores is not None:\n"

        "        _list(scores, \"scores\", len(raw), len(raw))\n"

        "    pieces, seen = [], set()\n"

        "    for i, p in enumerate(raw):\n"

        "        if isinstance(p, dict):\n"

        "            s = _str(p.get(\"piece\"), \"piece\", 1, MAX_PIECE_LEN)\n"

        "            sc = _num(p.get(\"score\"), \"score\", -1000.0, 1000.0)\n"

        "        else:\n"

        "            s = _str(p, \"piece\", 1, MAX_PIECE_LEN)\n"

        "            if scores is None:\n"

        "                _fail(\"scores required when vocab is a list\")\n"

        "            sc = _num(scores[i], \"score\", -1000.0, 1000.0)\n"

        "        if s in seen:\n"

        "            _fail(\"duplicate piece\")\n"

        "        seen.add(s)\n"

        "        pieces.append((s, sc, i))\n"

        "    unk_id = _int(m.get(\"unk_id\", 0), \"unk_id\", 0, len(pieces) - 1)\n"

        "    bos_id = _int(m.get(\"bos_id\", -1), \"bos_id\", -1, len(pieces) - 1)\n"

        "    eos_id = _int(m.get(\"eos_id\", -1), \"eos_id\", -1, len(pieces) - 1)\n"

        "    prefix = {}\n"

        "    for p in pieces:\n"

        "        prefix.setdefault(p[0][0], []).append(p)\n"

        "    for k in prefix:\n"

        "        prefix[k].sort(key=lambda p: (-len(p[0]), p[0]))\n"

        "    unk_score = m.get(\"unk_penalty\")\n"

        "    if unk_score is None:\n"

        "        unk_score = min(p[1] for p in pieces) - 10.0\n"

        "    unk_score = _num(unk_score, \"unk_penalty\", -1000.0, 1000.0)\n"

        "    rank = {}\n"

        "    if typ == \"bpe\":\n"

        "        merges = m.get(\"merges\", [])\n"

        "        _list(merges, \"merges\", 0, MAX_PIECES)\n"

        "        for mrg in merges:\n"

        "            parts = _str(mrg, \"merge\", 1, 128).split(\" \")\n"

        "            if len(parts) != 2 or not parts[0] or not parts[1]:\n"

        "                _fail(\"merge must be 'A B'\")\n"

        "            if (parts[0], parts[1]) in rank:\n"

        "                _fail(\"duplicate merge\")\n"

        "            rank[(parts[0], parts[1])] = len(rank)\n"

        "    return typ, pieces, prefix, unk_id, bos_id, eos_id, unk_score, rank\n"

        "\n"

        "def _sp_text(r, norm, low):\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    s = MARK + MARK.join(text.split())\n"

        "    if len(s) > MAX_CHARS + 1:\n"

        "        _fail(\"normalized text exceeds cap\")\n"

        "    return s\n"

        "\n"

        "def _viterbi(s, prefix, unk_id, unk_score, nbest):\n"

        "    n = len(s)\n"

        "    states = [[] for _ in range(n + 1)]\n"

        "    states[0] = [(0.0, ())]\n"

        "    steps = 0\n"

        "    for i in range(n + 1):\n"

        "        if not states[i]:\n"

        "            continue\n"

        "        states[i] = sorted(states[i], key=lambda x: (-x[0], x[1]))[:nbest]\n"

        "        if i == n:\n"

        "            continue\n"

        "        for sc, path in states[i]:\n";
    static char program_2[] =
        "            for piece, psc, pid in prefix.get(s[i], ()):\n"

        "                j = i + len(piece)\n"

        "                if j <= n and s.startswith(piece, i):\n"

        "                    states[j].append((sc + psc, path + (pid,)))\n"

        "                    steps += 1\n"

        "            states[i + 1].append((sc + unk_score, path + (unk_id,)))\n"

        "            steps += 1\n"

        "            if steps > MAX_TRANSITIONS:\n"

        "                _fail(\"Viterbi transition cap exceeded\")\n"

        "    return sorted(states[n], key=lambda x: (-x[0], x[1]))[:nbest]\n"

        "\n"

        "def _bpe_word(parts, rank, ids, unk_id):\n"

        "    steps = 0\n"

        "    while len(parts) > 1:\n"

        "        pick = None\n"

        "        for k in range(len(parts) - 1):\n"

        "            v = rank.get((parts[k], parts[k + 1]))\n"

        "            if v is not None and (pick is None or v < pick[0]):\n"

        "                pick = (v, k)\n"

        "        if pick is None:\n"

        "            break\n"

        "        k = pick[1]\n"

        "        parts = parts[:k] + [parts[k] + parts[k + 1]] + parts[k + 2:]\n"

        "        steps += 1\n"

        "        if steps > MAX_CHARS:\n"

        "            _fail(\"BPE merge cap exceeded\")\n"

        "    return parts\n"

        "\n"

        "def _bpe_path(s, rank, pieces, unk_id):\n"

        "    ids = {p[0]: p[2] for p in pieces}\n"

        "    names = []\n"

        "    for word in s.split(MARK)[1:]:\n"

        "        names.extend(_bpe_word([MARK] + list(word), rank, ids, unk_id))\n"

        "    return tuple(ids.get(p, unk_id) for p in names), tuple(names)\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"ids\"), \"mode\", (\"ids\", \"pieces\", \"nbest\", \"detail\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"NFKC\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    add_bos = _bool(_opt(r, \"add_bos\", False), \"add_bos\")\n"

        "    add_eos = _bool(_opt(r, \"add_eos\", False), \"add_eos\")\n"

        "    nbest = _int(_opt(r, \"nbest_size\", 1), \"nbest_size\", 1, MAX_NBEST)\n"

        "    typ, pieces, prefix, unk_id, bos_id, eos_id, unk_score, rank = _sp_model(r)\n"

        "    s = _sp_text(r, norm, low)\n"

        "    if typ == \"bpe\":\n"

        "        path, names = _bpe_path(s, rank, pieces, unk_id)\n"

        "        finals = [(0.0, path)]\n"

        "        pmap = {p[2]: p[0] for p in pieces}\n"

        "        all_names = [names]\n"

        "    else:\n"

        "        finals = _viterbi(s, prefix, unk_id, unk_score, nbest)\n"

        "        pmap = {p[2]: p[0] for p in pieces}\n"

        "        all_names = [tuple(pmap[i] for i in path) for _, path in finals]\n"

        "    if not finals:\n"

        "        _fail(\"no segmentation found\")\n"

        "    def decorate(path):\n"

        "        out = list(path)\n"

        "        if add_bos:\n"

        "            if bos_id < 0:\n"

        "                _fail(\"model has no bos_id\")\n"

        "            out.insert(0, bos_id)\n"

        "        if add_eos:\n"

        "            if eos_id < 0:\n"

        "                _fail(\"model has no eos_id\")\n"

        "            out.append(eos_id)\n"

        "        return out\n"

        "    if mode == \"nbest\":\n"

        "        return [{\"ids\": decorate(path), \"pieces\": [pmap[i] for i in path],\n"

        "                 \"score\": sc} for sc, path in finals]\n"

        "    ids = decorate(finals[0][1])\n"

        "    if mode == \"ids\":\n"

        "        return ids\n"

        "    if mode == \"pieces\":\n"

        "        return [pmap[i] for i in ids]\n"

        "    return {\"ids\": ids, \"pieces\": [pmap[i] for i in ids], \"score\": finals[0][0],\n"

        "            \"normalized\": s, \"model_type\": typ, \"normalize\": norm,\n"

        "            \"lowercase\": low, \"unk_id\": unk_id, \"unk_penalty\": unk_score,\n"

        "            \"nbest_size\": nbest, \"alternatives\": [{\"ids\": decorate(path),\n"

        "            \"pieces\": list(names), \"score\": sc}\n"

        "            for (sc, path), names in zip(finals, all_names)]}\n"

        "\n"

        "def _main():\n"

        "    try:\n"

        "        try:\n"

        "            r = json.load(sys.stdin)\n"

        "        except Exception:\n"

        "            _fail(\"invalid JSON request\")\n";
    static char program_3[] =
        "        if not isinstance(r, dict):\n"

        "            _fail(\"request must be an object\")\n"

        "        res = _run(r)\n"

        "        _write(res)\n"

        "        return 0\n"

        "    except _Bad as e:\n"

        "        _write({\"error\": str(e)[:160]})\n"

        "        return 2\n"

        "    except Exception:\n"

        "        _write({\"error\": \"internal error\"})\n"

        "        return 2\n"

        "\n"

        "sys.exit(_main())\n";
    char program[10452 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    memcpy(program + off, program_3, sizeof(program_3) - 1); off += sizeof(program_3) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
