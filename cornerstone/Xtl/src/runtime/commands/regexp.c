/* regexp and regsub use liblr for the capture-free regular subset and
 * PCRE2 for general ARE matching.
 *
 * The ARE preference selects the whole match before PCRE2 recovers its
 * captures. Capture ties in complex patterns still use PCRE2's ordering.
 * Embedded BRE/ERE modes and -about property flags are not implemented.
 */
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include "internal.h"
#include "liblr_bridge.h"
#include <ctype.h>
#include <limits.h>

int Xtl_CommandIndex(Xtl_Interp *, Xtl_Obj *, int, int *);

typedef struct { char *s; int n, cap; } Buffer;
static int append(Buffer *b, const char *s, int n) {
    if (n < 0 || n > INT_MAX - b->n - 1) return XTL_ERROR;
    int need = b->n + n + 1;
    if (need > b->cap) {
        int cap = need < 64 ? 64 : need;
        if (b->cap <= INT_MAX / 2 && cap < b->cap * 2) cap = b->cap * 2;
        char *p = dt_realloc(b->s, (size_t)cap);
        if (!p) return XTL_ERROR;
        b->s = p; b->cap = cap;
    }
    if (n) memcpy(b->s + b->n, s, (size_t)n);
    b->n += n; b->s[b->n] = 0;
    return XTL_OK;
}
static int chars(const char *s, int n) {
    int count = 0;
    for (int i = 0; i < n; i++) if (((unsigned char)s[i] & 0xc0) != 0x80) count++;
    return count;
}
static int byte_at(const char *s, int n, int index) {
    int i = 0;
    while (i < n && index-- > 0) {
        i++;
        while (i < n && ((unsigned char)s[i] & 0xc0) == 0x80) i++;
    }
    return i;
}
static int set_result(Xtl_Interp *ip, Xtl_Obj *o) {
    if (!o) return XTL_ERROR;
    Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); return XTL_OK;
}
static Xtl_Obj *capture(const char *s, PCRE2_SIZE *v, int group, int groups, int indices, int index_bias) {
    if (group >= groups || v[group * 2] == PCRE2_UNSET)
        return Xtl_NewStringObj(indices ? "-1 -1" : "", -1);
    int a = (int)v[group * 2], b = (int)v[group * 2 + 1];
    if (!indices) return Xtl_NewStringObj(s + a, b - a);
    return Xtl_ObjPrintf("%d %d", chars(s, a) + index_bias, chars(s, b) + index_bias - 1);
}
static int add_obj(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj *obj) {
    if (!obj) return XTL_ERROR;
    int rc = Xtl_ListObjAppendElement(ip, list, obj);
    Xtl_DecrRefCount(obj); return rc;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

typedef enum { NO_PREFERENCE, LONGEST, SHORTEST } Preference;

typedef struct {
    Preference preference;
    int variableWidth;
    int flatCaptures;
    int ambiguousOrder;
} PatternInfo;

typedef struct {
    const char *cursor, *end;
    int expanded, unsupported;
    uint32_t groups, maxGroups;
    Preference *capturePreferences;
} PatternScan;

typedef struct {
    PatternInfo info;
    Preference *capturePreferences;
    PCRE2_SIZE calloutPosition;
    uint32_t captures;
} MatchPolicy;

static void skip_expanded(PatternScan *s) {
    if (!s->expanded) return;
    while (s->cursor < s->end && isspace((unsigned char)*s->cursor)) ++s->cursor;
}

static void skip_class(PatternScan *s) {
    const char *p = s->cursor;
    if (p < s->end && *p == '^') ++p;
    if (p < s->end && *p == ']') ++p;
    while (p < s->end && *p != ']') {
        if (*p == '\\' && s->end - p > 1) {
            p += 2;
        } else if (s->end - p > 1 && *p == '[' && p[1] == ':') {
            p += 2;
            while (s->end - p > 1 && (*p != ':' || p[1] != ']')) ++p;
            if (s->end - p > 1) p += 2;
        } else {
            ++p;
        }
    }
    s->cursor = p < s->end ? p + 1 : p;
}

static void scan_quantifier(PatternScan *s, PatternInfo *atom, int *quantified) {
    skip_expanded(s);
    const char *p = s->cursor;
    if (p == s->end) return;
    int fixed = 0, variable = 0;
    if (*p == '*' || *p == '+' || *p == '?') {
        ++p;
        variable = 1;
    } else if (*p == '{') {
        const char *lower = ++p;
        while (p < s->end && isdigit((unsigned char)*p)) ++p;
        if (p == lower) return;
        const char *comma = p;
        if (p < s->end && *p == ',') {
            const char *upper = ++p;
            while (p < s->end && isdigit((unsigned char)*p)) ++p;
            /* A comma sets a preference even if the bounds are equal. */
            variable = p - upper != comma - lower ||
                       memcmp(lower, upper, (size_t)(p - upper)) != 0;
        } else {
            fixed = 1;
        }
        if (p == s->end || *p != '}') return;
        ++p;
    } else {
        return;
    }
    *quantified = 1;
    atom->variableWidth |= variable;
    int lazy = p < s->end && *p == '?';
    if (!fixed) atom->preference = lazy ? SHORTEST : LONGEST;
    s->cursor = p + lazy;
}

/* PCRE2 validates the pattern. This pass only computes the preference of
 * each branch/group: an alternation is greedy, and a concatenation takes
 * the first atom with a preference (ignoring lookaround constraints). */
static PatternInfo scan_pattern(PatternScan *s, int depth) {
    PatternInfo pattern = {.flatCaptures = 1};
    while (s->cursor < s->end && !s->unsupported) {
        skip_expanded(s);
        if (s->cursor == s->end || *s->cursor == ')') break;
        char ch = *s->cursor++;
        if (ch == '|') {
            pattern.preference = LONGEST;
            pattern.variableWidth = 1;
            pattern.flatCaptures = 0;
            pattern.ambiguousOrder = 1;
            continue;
        }
        PatternInfo atom = {0};
        uint32_t capture = 0;
        if (ch == '(') {
            int constraint = 0;
            if (s->cursor < s->end && *s->cursor == '?') {
                ++s->cursor;
                if (s->cursor < s->end && *s->cursor == ':') {
                    ++s->cursor;
                } else {
                    if (s->cursor < s->end && *s->cursor == '<') ++s->cursor;
                    if (s->cursor == s->end || (*s->cursor != '=' && *s->cursor != '!')) {
                        s->unsupported = 1;
                        break;
                    }
                    ++s->cursor;
                    constraint = 1;
                }
            } else {
                capture = ++s->groups;
            }
            if (depth >= 256 || s->groups > s->maxGroups ||
                (s->cursor < s->end && *s->cursor == '*')) {
                s->unsupported = 1;
                break;
            }
            atom = scan_pattern(s, depth + 1);
            if (s->cursor < s->end && *s->cursor == ')') ++s->cursor;
            if (constraint) atom = (PatternInfo){0};
        } else if (ch == '[') {
            skip_class(s);
        } else if (ch == '\\' && s->cursor < s->end) {
            ch = *s->cursor++;
            if (ch == 'x' && s->cursor < s->end && *s->cursor == '{') {
                while (s->cursor < s->end && *s->cursor != '}') ++s->cursor;
                if (s->cursor < s->end) ++s->cursor;
            } else if (ch >= '1' && ch <= '9') {
                atom.variableWidth = 1; /* A backreference depends on the capture. */
                while (s->cursor < s->end && isdigit((unsigned char)*s->cursor)) ++s->cursor;
            }
        }
        int quantified = 0;
        scan_quantifier(s, &atom, &quantified);
        /* Within one capture, PCRE's local greediness can disagree with
         * its ARE preference when the capture has alternation or mixes
         * greedy and lazy atoms. Uniform branches already try the capture
         * lengths in the desired order. */
        pattern.ambiguousOrder |= atom.ambiguousOrder ||
                                  (depth > 0 && pattern.preference != NO_PREFERENCE &&
                                   atom.preference != NO_PREFERENCE &&
                                   pattern.preference != atom.preference);
        if (pattern.preference == NO_PREFERENCE) pattern.preference = atom.preference;
        pattern.variableWidth |= atom.variableWidth;
        if (depth == 0) {
            if ((!capture && atom.variableWidth) || (capture && (quantified || capture != s->groups)))
                pattern.flatCaptures = 0;
            if (capture) s->capturePreferences[capture] = atom.preference;
        }
    }
    return pattern;
}

static pcre2_code *compile(Xtl_Interp *ip, Xtl_Obj *pattern, uint32_t flags, int stop,
                           MatchPolicy *policy) {
    int len; const char *s = Xtl_GetStringFromObj(pattern, &len);
    Buffer b = {0};
    int quoted = 0, flavor = 0, inclass = 0, class_first = 0, newline_guard = 0;
    if (len >= 4 && (!memcmp(s, "***:", 4) || !memcmp(s, "***=", 4))) {
        quoted = s[3] == '=';
        s += 4;
        len -= 4;
    }
    /* Tcl's embedded mode letters are a single initial option group, not
     * PCRE's inline option grammar. */
    if (!quoted && len >= 4 && s[0] == '(' && s[1] == '?') {
        int end = 2;
        while (end < len && s[end] && strchr("bceimnpqstwx", s[end])) end++;
        if (end > 2 && end < len && s[end] == ')') {
            for (int j = 2; j < end; j++) {
                switch (s[j]) {
                case 'i': flags |= PCRE2_CASELESS; break;
                case 'c': flags &= ~PCRE2_CASELESS; break;
                case 'x': flags |= PCRE2_EXTENDED; break;
                case 't': flags &= ~PCRE2_EXTENDED; break;
                case 'm':
                case 'n': stop = 1; flags &= ~PCRE2_DOTALL; flags |= PCRE2_MULTILINE; break;
                case 'p': stop = 1; flags &= ~(PCRE2_DOTALL | PCRE2_MULTILINE); break;
                case 'w': stop = 0; flags |= PCRE2_DOTALL | PCRE2_MULTILINE; break;
                case 's': stop = 0; flags |= PCRE2_DOTALL; flags &= ~PCRE2_MULTILINE; break;
                case 'b': case 'e': case 'q': flavor = s[j]; break;
                }
            }
            s += end + 1; len -= end + 1;
        }
    }
    if (flavor == 'b' || flavor == 'e') {
        Xtl_SetError(ip, "embedded BRE and ERE regexp modes are not supported");
        return NULL;
    }
    if (append(&b, "(?:", 3)) goto oom;
    if (quoted || flavor == 'q') {
        flags &= ~PCRE2_EXTENDED;
        for (int i = 0; i < len; i++) {
            if (s[i] && strchr("\\.^$|?*+()[]{}", s[i]) && append(&b, "\\", 1)) goto oom;
            if (append(&b, s + i, 1)) goto oom;
        }
    } else for (int i = 0; i < len; i++) {
        if (!inclass && ((flags & PCRE2_EXTENDED) && s[i] == '#')) {
            int end = i + 1;
            while (end < len && s[end] != '\n') end++;
            i = end - 1;
            continue;
        }
        if (!inclass && len - i >= 3 && !memcmp(s + i, "(?#", 3)) {
            int end = i + 3;
            while (end < len && s[end] != ')') end++;
            if (end < len) end++;
            else {
                Xtl_SetError(ip, "couldn't compile regular expression pattern: missing close parenthesis");
                dt_free(b.s);
                return NULL;
            }
            i = end - 1;
            continue;
        }
        if (s[i] == '\\' && i + 1 < len) {
            char c = s[++i]; const char *t = NULL;
            class_first = 0;
            if (inclass && c && strchr("DSWAmMyYzZ", c)) goto bad_escape;
            if (!inclass) {
                if (c == 'm') t = "(?<!\\w)(?=\\w)";
                else if (c == 'M') t = "(?<=\\w)(?!\\w)";
                else if (c == 'y') t = "\\b";
                else if (c == 'Y') t = "\\B";
                else if (c == 'Z') t = "\\z";
            }
            if (c == 'b') t = "\\x08";
            else if (c == 'B') t = "\\x5c";
            else if (c == 'v') t = "\\x0b";
            else if (c == 'c' || c == 'x' || c == 'u' || c == 'U') {
                unsigned value = 0;
                int n = 0;
                if (c == 'c') {
                    if (i + 1 >= len) goto bad_escape;
                    value = (unsigned char)s[++i] & 31;
                } else {
                    int max = c == 'x' ? 2 : c == 'u' ? 4 : 8;
                    while (n < max && i + 1 < len) {
                        int digit = hex_digit(s[i + 1]);
                        if (digit < 0 || value * 16 + (unsigned)digit > 0x10ffff) break;
                        value = value * 16 + (unsigned)digit;
                        i++; n++;
                    }
                    if (!n) goto bad_escape;
                }
                char escaped[16];
                int count = snprintf(escaped, sizeof(escaped), "\\x{%x}", value);
                if (append(&b, escaped, count)) goto oom;
                continue;
            } else if (((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) &&
                       !t && !strchr("adDefnrsStwWAz", c)) goto bad_escape;
            if (t) { if (append(&b, t, (int)strlen(t))) goto oom; }
            else if (!inclass && stop && c && strchr("DSW", c)) {
                if (append(&b, "(?:(?!\\n)\\", 10) || append(&b, &c, 1) || append(&b, ")", 1))
                    goto oom;
            }
            else if (append(&b, "\\", 1) || append(&b, &c, 1)) goto oom;
        } else {
            if (s[i] == '[' && !inclass) {
                inclass = class_first = 1;
                if (i + 1 < len && s[i + 1] == '^') {
                    newline_guard = stop;
                    if ((newline_guard && append(&b, "(?:(?!\\n)", 9)) || append(&b, "[^", 2)) goto oom;
                    i++;
                    continue;
                }
            } else if (inclass) {
                if (s[i] == '[' && i + 1 < len && s[i + 1] == ':') {
                    int end = i + 2;
                    while (end + 1 < len && (s[end] != ':' || s[end + 1] != ']')) end++;
                    if (end + 1 < len) {
                        if (append(&b, s + i, end + 2 - i)) goto oom;
                        i = end + 1;
                        class_first = 0;
                        continue;
                    }
                }
                if (s[i] == ']' && !class_first) {
                    inclass = 0;
                    if (newline_guard) {
                        if (append(&b, "])", 2)) goto oom;
                        newline_guard = 0;
                        continue;
                    }
                }
                class_first = 0;
            }
            if (append(&b, s + i, 1)) goto oom;
        }
    }
    int bodyLength = b.n - 3;
    if (append(&b, ")(?C255)", 8)) goto oom;
    policy->calloutPosition = (PCRE2_SIZE)b.n;
    int err; PCRE2_SIZE where;
    pcre2_code *re = pcre2_compile((PCRE2_SPTR)b.s, b.n,
        flags | PCRE2_UTF | PCRE2_UCP | PCRE2_DOLLAR_ENDONLY | PCRE2_NO_AUTO_POSSESS,
        &err, &where, NULL);
    if (!re) {
        PCRE2_UCHAR message[256];
        pcre2_get_error_message(err, message, sizeof(message));
        Xtl_SetError(ip, "couldn't compile regular expression pattern: %s", (char *)message);
    } else if (!quoted && flavor != 'q') {
        pcre2_pattern_info(re, PCRE2_INFO_CAPTURECOUNT, &policy->captures);
        policy->capturePreferences = dt_calloc((size_t)policy->captures + 1, sizeof(Preference));
        if (!policy->capturePreferences) {
            pcre2_code_free(re);
            goto oom;
        }
        PatternScan scan = {.cursor = b.s + 3, .end = b.s + 3 + bodyLength,
                            .expanded = (flags & PCRE2_EXTENDED) != 0, .maxGroups = policy->captures,
                            .capturePreferences = policy->capturePreferences};
        policy->info = scan_pattern(&scan, 0);
        if (scan.unsupported || scan.groups != policy->captures)
            policy->info = (PatternInfo){0};
    }
    dt_free(b.s);
    return re;
bad_escape:
    dt_free(b.s); Xtl_SetError(ip, "couldn't compile regular expression pattern: invalid escape"); return NULL;
oom:
    dt_free(b.s); Xtl_SetError(ip, "out of memory"); return NULL;
}

typedef struct {
    const MatchPolicy *policy;
    pcre2_match_data *dfa;
    pcre2_match_context *context;
    PCRE2_SIZE *best;
    PCRE2_SIZE wantedEnd;
    int found, rankCaptures;
} MatchSelection;

static PCRE2_SIZE capture_length(const PCRE2_SIZE *offsets, uint32_t group, uint32_t limit) {
    if (group >= limit || offsets[group * 2] == PCRE2_UNSET) return 0;
    return offsets[group * 2 + 1] - offsets[group * 2];
}

static int better_captures(MatchSelection *match, pcre2_callout_block *block) {
    for (uint32_t group = 1; group <= match->policy->captures; ++group) {
        Preference preference = match->policy->capturePreferences[group];
        if (preference == NO_PREFERENCE) continue;
        PCRE2_SIZE length = capture_length(block->offset_vector, group, block->capture_top);
        PCRE2_SIZE best = capture_length(match->best, group, match->policy->captures + 1);
        if (length != best) return preference == SHORTEST ? length < best : length > best;
    }
    return 0;
}

static int select_at_end(pcre2_callout_block *block, void *clientData) {
    MatchSelection *match = clientData;
    if (block->callout_number != 255 || block->pattern_position != match->policy->calloutPosition)
        return 0;
    PCRE2_SIZE end = block->current_position;
    if (match->wantedEnd != PCRE2_UNSET) {
        if (end != match->wantedEnd) return 1;
        if (!match->rankCaptures) return 0;
    }
    if (match->found) {
        PCRE2_SIZE bestEnd = match->best[1];
        if (end == bestEnd) {
            if (!match->rankCaptures || !better_captures(match, block)) return 1;
        } else if (match->policy->info.preference == SHORTEST ? end > bestEnd : end < bestEnd) {
            return 1;
        }
    }
    match->found = 1;
    match->best[0] = block->start_match;
    match->best[1] = end;
    for (uint32_t group = 1; group <= match->policy->captures; ++group) {
        const PCRE2_SIZE *v = block->offset_vector;
        match->best[2 * group] = group < block->capture_top ? v[2 * group] : PCRE2_UNSET;
        match->best[2 * group + 1] = group < block->capture_top ? v[2 * group + 1] : PCRE2_UNSET;
    }
    /* Reject tentatively so PCRE2 looks for another decomposition. */
    return 1;
}

static int match_are(pcre2_code *re, PCRE2_SPTR subject, PCRE2_SIZE length, PCRE2_SIZE start,
                     uint32_t flags, pcre2_match_data *data, MatchSelection *match,
                     int needEnd, int needCaptures) {
    const MatchPolicy *policy = match->policy;
    if (!needEnd || !policy->info.variableWidth)
        return pcre2_match(re, subject, length, start, flags, data, NULL);

    /* DFA matching selects the earliest start and the preferred end in a
     * single pass. Keep the whole subject when reconstructing captures:
     * lookaround, word boundaries and anchors may inspect past that end. */
    int workspace[512];
    uint32_t dfaFlags = flags | (policy->info.preference == SHORTEST ? PCRE2_DFA_SHORTEST : 0);
    int rc = pcre2_dfa_match(re, subject, length, start, dfaFlags, match->dfa, NULL,
                             workspace, sizeof(workspace) / sizeof(*workspace));
    PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(data);
    match->wantedEnd = PCRE2_UNSET;
    if (rc >= 0) {
        const PCRE2_SIZE *bounds = pcre2_get_ovector_pointer(match->dfa);
        start = bounds[0];
        match->wantedEnd = bounds[1];
        if (!needCaptures || !policy->captures) {
            offsets[0] = start;
            offsets[1] = match->wantedEnd;
            for (uint32_t group = 1; group <= policy->captures; ++group)
                offsets[2 * group] = offsets[2 * group + 1] = PCRE2_UNSET;
            return 1;
        }
    } else {
        if (rc != PCRE2_ERROR_DFA_UITEM && rc != PCRE2_ERROR_DFA_UCOND &&
            rc != PCRE2_ERROR_DFA_UFUNC && rc != PCRE2_ERROR_DFA_WSSIZE)
            return rc;
        /* In particular, DFA matching does not handle backreferences.
         * Find the earliest start first, then compare the possible ends. */
        rc = pcre2_match(re, subject, length, start, flags, data, NULL);
        if (rc < 0) return rc;
        start = offsets[0];
    }
    match->found = 0;
    match->rankCaptures = needCaptures && policy->info.flatCaptures && policy->info.ambiguousOrder &&
                          policy->captures > 1 && match->wantedEnd != start;
    rc = pcre2_match(re, subject, length, start, flags | PCRE2_ANCHORED, data, match->context);
    if (rc == PCRE2_ERROR_NOMATCH && match->found) {
        memcpy(offsets, match->best, ((size_t)policy->captures + 1) * 2 * sizeof(*offsets));
        return (int)policy->captures + 1;
    }
    return rc;
}

static int regexp_cmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    int sub = cd != NULL, all = 0, indices = 0, inlining = 0, about = 0;
    int command = 0, stop = 0, anchor = 0, nocase = 0, expanded = 0, startarg = -1;
    int i = 1, rc = XTL_OK, count = 0;
    const char *const opts[] = {"-all","-about","-command","-expanded","-indices",
        "-inline","-line","-lineanchor","-linestop","-nocase","-start"};
    for (; i < objc; i++) {
        const char *s = Xtl_GetString(objv[i]);
        if (s[0] != '-' || !s[1]) break;
        if (!strcmp(s, "--")) { i++; break; }
        int found = -1, matches = 0;
        for (int j = 0; j < 11; j++) {
            if ((sub && (j == 1 || j == 4 || j == 5)) || (!sub && j == 2)) continue;
            if (!strcmp(opts[j], s)) { found = j; matches = 1; break; }
            if (!strncmp(opts[j], s, strlen(s))) { found = j; matches++; }
        }
        if (matches != 1) return Xtl_SetError(ip, "bad option \"%s\"", s);
        switch (found) {
        case 0: all = 1; break; case 1: about = 1; break; case 2: command = 1; break;
        case 3: expanded = 1; break; case 4: indices = 1; break; case 5: inlining = 1; break;
        case 6: stop = anchor = 1; break; case 7: anchor = 1; break;
        case 8: stop = 1; break; case 9: nocase = 1; break;
        case 10: if (++i == objc) return Xtl_SetError(ip, "missing argument to -start"); startarg = i; break;
        }
    }
    int remain = objc - i;
    if ((!sub && about && (remain < 1 || remain > 2)) ||
        (!sub && !about && remain < 2) || (sub && (remain < 3 || remain > 4)))
        return Xtl_WrongArgs(ip, sub ? "regsub ?switches? exp string subSpec ?varName?" :
                                      "regexp ?switches? exp string ?matchVar? ?subMatchVar ...?");
    if (inlining && remain > 2) return Xtl_SetError(ip, "regexp match variables not allowed when using -inline");
    if (about) return Xtl_SetError(ip, "regexp -about is not supported");
    Xtl_Obj *input = objv[i+1];
    int len; const char *text = Xtl_GetStringFromObj(input, &len);
    int start = 0, index_bias = 0;
    if (startarg >= 0) {
        int n = chars(text, len);
        if (Xtl_CommandIndex(ip, objv[startarg], n, &start) != XTL_OK) return XTL_ERROR;
        if (start < 0) start = 0;
        if (start > n) index_bias = start - n;
    }
    uint32_t flags = (nocase ? PCRE2_CASELESS : 0) | (expanded ? PCRE2_EXTENDED : 0) |
        (stop ? 0 : PCRE2_DOTALL) | (anchor ? PCRE2_MULTILINE : 0);
    MatchPolicy policy = {0};
    pcre2_code *re = NULL;
    pcre2_match_data *data = NULL;
    uint32_t captures = 0;
    MatchSelection match = {.policy = &policy};
    int needEnd = sub || all || inlining || remain > 2;
    int needCaptures = sub || inlining || remain > 3;
    Xtl_Obj *list = inlining ? Xtl_NewListObj() : NULL;
    Buffer out = {0};
    int origin = byte_at(text, len, start), pos = origin, copied = 0;
    int pattern_length, replacement_length = 0;
    const char *pattern = Xtl_GetStringFromObj(objv[i], &pattern_length);
    Xtl_LrRegex *regex = nocase || expanded ? NULL :
        Xtl_LrRegexCompile(pattern, (size_t)pattern_length, text + origin, (size_t)(len - origin));
    const char *replacement = sub ? Xtl_GetStringFromObj(objv[i + 2], &replacement_length) : NULL;
    int literal_empty = sub && all && !command && !start && !pattern_length &&
        !memchr(replacement, '\\', (size_t)replacement_length) &&
        !memchr(replacement, '&', (size_t)replacement_length);
    if (inlining && !list) { rc = Xtl_SetError(ip, "out of memory"); goto done; }
    for (;;) {
        if (!regex && !re) {
            re = compile(ip, objv[i], flags, stop, &policy);
            if (!re) { rc = XTL_ERROR; goto done; }
            captures = policy.captures;
            pcre2_pattern_info(re, PCRE2_INFO_ALLOPTIONS, &flags);
            data = pcre2_match_data_create_from_pattern(re, NULL);
            if (!data) { rc = Xtl_SetError(ip, "out of memory"); goto done; }
            if (needEnd && policy.info.variableWidth) {
                match.dfa = pcre2_match_data_create(1, NULL);
                match.context = pcre2_match_context_create(NULL);
                match.best = dt_malloc(((size_t)captures + 1) * 2 * sizeof(*match.best));
                if (!match.dfa || !match.context || !match.best) {
                    rc = Xtl_SetError(ip, "out of memory");
                    goto done;
                }
                pcre2_set_callout(match.context, select_at_end, &match);
            }
        }
        if (pos > len || (sub && index_bias) || (literal_empty && pos == len)) break;
        size_t bounds[2];
        PCRE2_SIZE *v = bounds;
        if (regex) {
            int m = Xtl_LrRegexFind(regex, text + origin, (size_t)(len - origin),
                                   (size_t)(pos - origin), bounds);
            if (m == XTL_LR_REGEX_NOMATCH) break;
            if (m == XTL_LR_REGEX_FALLBACK) {
                Xtl_LrRegexFree(regex);
                regex = NULL;
                continue;
            }
        } else {
            int notbol = index_bias || (origin && (!(flags & PCRE2_MULTILINE) || text[origin - 1] != '\n'));
            int m = match_are(re, (PCRE2_SPTR)(text + origin), len - origin, pos - origin,
                              notbol ? PCRE2_NOTBOL : 0, data, &match, needEnd, captures && needCaptures);
            if (m == PCRE2_ERROR_NOMATCH) break;
            if (m < 0) { rc = Xtl_SetError(ip, "regular expression matching failed (%d)", m); goto done; }
            v = pcre2_get_ovector_pointer(data);
        }
        for (uint32_t j = 0; j <= captures; j++) {
            if (v[j*2] != PCRE2_UNSET) {
                v[j*2] += (PCRE2_SIZE)origin;
                v[j*2+1] += (PCRE2_SIZE)origin;
            }
        }
        int a = (int)v[0], b = (int)v[1];
        count++;
        if (!sub) {
            int n = inlining ? (int)captures + 1 : remain - 2;
            for (int j = 0; j < n; j++) {
                Xtl_Obj *o = capture(text, v, j, (int)captures + 1, indices, index_bias);
                if (!o) { rc = XTL_ERROR; goto done; }
                if (inlining) rc = Xtl_ListObjAppendElement(ip, list, o);
                else rc = Xtl_SetVar(ip, Xtl_GetString(objv[i+2+j]), o, XTL_LEAVE_ERR_MSG);
                Xtl_DecrRefCount(o);
                if (rc != XTL_OK) goto done;
            }
        } else {
            if (append(&out, text + copied, a - copied)) { rc = XTL_ERROR; goto done; }
            if (command) {
                int n;
                if (Xtl_ListObjLength(ip, objv[i+2], &n) != XTL_OK) { rc = XTL_ERROR; goto done; }
                if (!n) { rc = Xtl_SetError(ip, "empty command prefix"); goto done; }
                Xtl_Obj *prefix = Xtl_DuplicateObj(objv[i+2]);
                if (!prefix) { rc = XTL_ERROR; goto done; }
                for (uint32_t j = 0; j <= captures && rc == XTL_OK; j++)
                    rc = add_obj(ip, prefix, capture(text, v, (int)j, (int)captures+1, 0, 0));
                if (rc == XTL_OK) rc = Xtl_EvalObjEx(ip, prefix, 0);
                Xtl_DecrRefCount(prefix);
                if (rc != XTL_OK) goto done;
                int sl; const char *sr = Xtl_GetStringFromObj(Xtl_GetObjResult(ip), &sl);
                if (append(&out, sr, sl)) { rc = XTL_ERROR; goto done; }
            } else {
                int sl; const char *spec = Xtl_GetStringFromObj(objv[i+2], &sl);
                for (int j = 0; j < sl; j++) {
                    int group = -1;
                    if (spec[j] == '&') group = 0;
                    else if (spec[j] == '\\' && j+1 < sl) {
                        char c = spec[++j];
                        if (c >= '0' && c <= '9') group = c-'0';
                        else if (c == '\\' || c == '&') { if (append(&out, &c, 1)) { rc = XTL_ERROR; goto done; } continue; }
                        else { if (append(&out, "\\", 1) || append(&out, &c, 1)) { rc = XTL_ERROR; goto done; } continue; }
                    }
                    if (group >= 0) {
                        if (group <= (int)captures && v[2*group] != PCRE2_UNSET &&
                            append(&out, text + v[2*group], (int)(v[2*group+1]-v[2*group]))) { rc = XTL_ERROR; goto done; }
                    } else if (append(&out, spec+j, 1)) { rc = XTL_ERROR; goto done; }
                }
            }
            copied = b;
        }
        if (!all) break;
        if (a == b) {
            if (b == len) break;
            pos = b + 1;
            while (pos < len && ((unsigned char)text[pos] & 0xc0) == 0x80) pos++;
        } else pos = b;
    }
    if (sub) {
        if (append(&out, text + copied, len - copied)) { rc = XTL_ERROR; goto done; }
        Xtl_Obj *o = Xtl_NewStringObj(out.s ? out.s : "", out.n);
        if (!o) { rc = XTL_ERROR; goto done; }
        if (remain == 4) {
            rc = Xtl_SetVar(ip, Xtl_GetString(objv[i+3]), o, XTL_LEAVE_ERR_MSG);
            Xtl_DecrRefCount(o);
            if (rc == XTL_OK) rc = set_result(ip, Xtl_NewIntObj(count));
        } else rc = set_result(ip, o);
    } else if (inlining) Xtl_SetObjResult(ip, list);
    else rc = set_result(ip, Xtl_NewIntObj(count));
 done:
    Xtl_LrRegexFree(regex);
    if (list) Xtl_DecrRefCount(list);
    if (data) pcre2_match_data_free(data);
    if (match.dfa) pcre2_match_data_free(match.dfa);
    if (match.context) pcre2_match_context_free(match.context);
    dt_free(match.best);
    dt_free(policy.capturePreferences);
    pcre2_code_free(re); dt_free(out.s);
    return rc;
}

int Xtl_RegexpCmdInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "regexp", regexp_cmd, NULL, NULL) != XTL_OK) return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "regsub", regexp_cmd, (void *)1, NULL);
}
