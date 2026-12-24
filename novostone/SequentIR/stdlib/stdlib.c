#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "sequentir/embed.h"
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
/* Native libraries use exactly the same ABI as third-party extensions. */
#define CORE(fn,operation) static int fn(seq_context *c,const char *s,seq_sink out,void *u){return seq_core(c,operation,s,out,u);}
CORE(verify,"verify")
CORE(meta_function,"function")
CORE(serialize,"serialize")
CORE(analyze,"analyze")
CORE(rewrite,"rewrite")
CORE(compile,"compile")
CORE(schedule,"schedule")
CORE(run,"run")
CORE(symbols,"symbols")
CORE(externals,"externals")
CORE(cfg,"cfg")
CORE(resources,"resources")
CORE(layout,"layout")
CORE(alloc,"memory.allocate")
CORE(release,"memory.release")
CORE(used,"memory.used")
CORE(readmem,"memory.read")
CORE(writemem,"memory.write")
CORE(copymem,"memory.copy")
CORE(alignmem,"memory.align_up")
CORE(version,"version")
CORE(libraries,"libraries")
static int sink(seq_context *c,const char *s,seq_sink out,void *u){
    if(seq_send(c,s,strlen(s)))return 1;
    return out(u,s,strlen(s));
}
struct relay {seq_context *ctx;seq_sink out;void *user;};
static int relay_output(void *ptr,const char *s,size_t n){
    struct relay *r=(struct relay*)ptr;
    if(seq_send(r->ctx,s,n))return 1;
    return r->out(r->user,s,n);
}
static int meta_send(seq_context *c,const char *s,seq_sink out,void *u){
    struct relay r={c,out,u};return seq_core(c,"serialize",s,relay_output,&r);
}
static int meta_fragment(seq_context *c,const char *s,seq_sink out,void *u){
    const char prefix[]="sequent 1\n";size_t n=strlen(s);char *full;
    int status;
    if(n>8u*1024u*1024u)return 1;
    full=(char*)malloc(sizeof(prefix)+n);if(!full)return 1;
    memcpy(full,prefix,sizeof(prefix)-1);memcpy(full+sizeof(prefix)-1,s,n+1);
    status=seq_core(c,"serialize",full,out,u);free(full);return status;
}
static int text_length(seq_context *c,const char *s,seq_sink out,void *u){
    char b[40];int n;(void)c;n=snprintf(b,sizeof(b),"%zu",strlen(s));return n<0?1:out(u,b,(size_t)n);
}
/* Use ASCII whitespace explicitly, independent of the host locale. */
static int text_space(char ch){
    return ch==' '||ch=='\t'||ch=='\n'||ch=='\r'||ch=='\v'||ch=='\f';
}
/* Count Unicode scalar values, rejecting overlong, surrogate and out-of-range
 * encodings. The existing text.length remains a byte count. */
static int text_utf8_length(seq_context *c,const char *s,seq_sink out,void *u){
    const unsigned char *p=(const unsigned char*)s;
    size_t count=0;char b[40];int n;(void)c;
    while(*p){
        unsigned char a=*p++;
        if(a<0x80){}
        else if(a>=0xc2&&a<=0xdf){
            if(*p<0x80||*p>0xbf)return 1;
            ++p;
        }else if(a>=0xe0&&a<=0xef){
            unsigned char b1=*p;
            if(b1<0x80||b1>0xbf||(a==0xe0&&b1<0xa0)||(a==0xed&&b1>0x9f))return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;++p;
        }else if(a>=0xf0&&a<=0xf4){
            unsigned char b1=*p;
            if(b1<0x80||b1>0xbf||(a==0xf0&&b1<0x90)||(a==0xf4&&b1>0x8f))return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;++p;
        }else return 1;
        ++count;
    }
    n=snprintf(b,sizeof(b),"%zu",count);return n<0?1:out(u,b,(size_t)n);
}
/* Trimming is deliberately ASCII-only and preserves all other bytes. */
static int text_trim(seq_context *c,const char *s,seq_sink out,void *u){
    const char *end;(void)c;
    while(text_space(*s))++s;
    end=s+strlen(s);
    while(end>s&&text_space(end[-1]))--end;
    return out(u,s,(size_t)(end-s));
}
static int math_sum(seq_context *c,const char *s,seq_sink out,void *u){
    uint32_t v=0;char *end;char b[40];int n;(void)c;
    while(*s){while(text_space(*s))++s;if(!*s)break;if(*s<'0'||*s>'9')return 1;
        errno=0;unsigned long x=strtoul(s,&end,10);if(errno||x>UINT32_MAX||end==s||(*end&&!text_space(*end)))return 1;v+=(uint32_t)x;s=end;}
    n=snprintf(b,sizeof(b),"%lu",(unsigned long)v);return n<0?1:out(u,b,(size_t)n);
}
static int popcount(seq_context *c,const char *s,seq_sink out,void *u){
    char *end;char b[40];unsigned long v;unsigned n=0;int len;(void)c;
    if(*s<'0'||*s>'9')return 1;
    errno=0;v=strtoul(s,&end,10);if(errno||*end||v>UINT32_MAX)return 1;
    while(v){v&=v-1;++n;}len=snprintf(b,sizeof(b),"%u",n);return len<0?1:out(u,b,(size_t)len);
}

struct field { const char *data; size_t length; };
struct fields { const char *next, *end; };
struct buffer { char *data; size_t length, capacity; };

static struct fields words(struct field field) {
    return (struct fields){field.data, field.data + field.length};
}

static struct fields input_words(const char *input) {
    return words((struct field){input, strlen(input)});
}

static struct field next_word(struct fields *in) {
    while (in->next != in->end && text_space(*in->next)) ++in->next;
    const char *start = in->next;
    while (in->next != in->end && !text_space(*in->next)) ++in->next;
    return (struct field){start, (size_t)(in->next - start)};
}

static int split_line(const char **input, struct field *line) {
    const char *end = strchr(*input, '\n');
    if (!end) return 1;
    *line = (struct field){*input, (size_t)(end - *input)};
    *input = end + 1;
    return 0;
}

static int equals(struct field field, const char *text) {
    return field.length == strlen(text) && memcmp(field.data, text, field.length) == 0;
}

static int read_uint(struct field field, uint64_t *value) {
    uint64_t parsed = 0;
    if (!field.length) return 1;
    for (size_t i = 0; i < field.length; ++i) {
        unsigned char digit = (unsigned char)field.data[i];
        if (digit < '0' || digit > '9') return 1;
        digit -= '0';
        if (parsed > (UINT64_MAX - digit) / 10) return 1;
        parsed = parsed * 10 + digit;
    }
    *value = parsed;
    return 0;
}

static int next_size(struct fields *in, size_t *value) {
    uint64_t parsed;
    if (read_uint(next_word(in), &parsed) || parsed > SIZE_MAX) return 1;
    *value = (size_t)parsed;
    return 0;
}

static void *reserve(void *data, size_t *capacity, size_t needed, size_t element_size) {
    if (needed <= *capacity) return data;
    size_t max_count = SIZE_MAX / element_size;
    if (needed > max_count) return NULL;
    size_t count = *capacity > max_count / 2 ? max_count : *capacity * 2;
    if (count < needed) count = needed;
    void *grown = realloc(data, count * element_size);
    if (grown) *capacity = count;
    return grown;
}

static int append(struct buffer *buf, const char *data, size_t length) {
    if (!length) return 0;
    if (length > SIZE_MAX - buf->length) return 1;
    char *grown = reserve(buf->data, &buf->capacity, buf->length + length, 1);
    if (!grown) return 1;
    buf->data = grown;
    memcpy(buf->data + buf->length, data, length);
    buf->length += length;
    return 0;
}

static int finish(struct buffer *buf, int status, seq_sink out, void *u) {
    if (!status) status = out(u, buf->data ? buf->data : "", buf->length);
    free(buf->data);
    return status;
}

typedef char uint_text[sizeof(uintmax_t) * CHAR_BIT];

static struct field format_uint(uint_text text, uintmax_t value) {
    char *end = text + sizeof(uint_text);
    char *start = end;
    do {
        *--start = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    return (struct field){start, (size_t)(end - start)};
}

static int append_uint(struct buffer *buf, uintmax_t value) {
    uint_text text;
    struct field digits = format_uint(text, value);
    return append(buf, digits.data, digits.length);
}

static int emit_uint(seq_sink out, void *u, uintmax_t value) {
    uint_text text;
    struct field digits = format_uint(text, value);
    return out(u, digits.data, digits.length);
}

static int string_replace(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    const size_t max_result = 16u * 1024u * 1024u;
    struct field needle, replacement;
    if (split_line(&s, &needle) || !needle.length || split_line(&s, &replacement)) return 1;
    char *search = malloc(needle.length + 1);
    if (!search) return 1;
    memcpy(search, needle.data, needle.length);
    search[needle.length] = '\0';

    size_t matches = 0, length = strlen(s);
    const char *cursor = s;
    const char *match;
    while ((match = strstr(cursor, search))) {
        ++matches;
        cursor = match + needle.length;
    }

    int status = 1;
    if (replacement.length > needle.length) {
        size_t growth = replacement.length - needle.length;
        if (length > max_result || matches > (max_result - length) / growth) goto done;
        length += matches * growth;
    } else {
        /* Disjoint matches cover at most the length of the input text. */
        length -= matches * (needle.length - replacement.length);
        if (length > max_result) goto done;
    }

    char *result = malloc(length ? length : 1);
    if (!result) goto done;
    char *write = result;
    while ((match = strstr(s, search))) {
        size_t prefix = (size_t)(match - s);
        memcpy(write, s, prefix);
        write += prefix;
        memcpy(write, replacement.data, replacement.length);
        write += replacement.length;
        s = match + needle.length;
    }
    memcpy(write, s, strlen(s));
    status = out(u, result, length);
    free(result);
done:
    free(search);
    return status;
}

static int bytes_hex_encode(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    static const char digits[] = "0123456789abcdef";
    size_t length = strlen(s);
    if (length > SIZE_MAX / 2) return 1;
    char *encoded = malloc(length ? length * 2 : 1);
    if (!encoded) return 1;
    for (size_t i = 0; i < length; ++i) {
        unsigned char byte = (unsigned char)s[i];
        encoded[2 * i] = digits[byte >> 4];
        encoded[2 * i + 1] = digits[byte & 15];
    }
    int status = out(u, encoded, length * 2);
    free(encoded);
    return status;
}

static int hex_digit(char digit) {
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    return -1;
}

static int bytes_hex_decode(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    size_t length = strlen(s);
    if (length % 2) return 1;
    unsigned char *decoded = malloc(length ? length / 2 : 1);
    if (!decoded) return 1;
    int status = 1;
    for (size_t i = 0; i < length; i += 2) {
        int high = hex_digit(s[i]), low = hex_digit(s[i + 1]);
        if (high < 0 || low < 0) goto done;
        decoded[i / 2] = (unsigned char)(high * 16 + low);
    }
    status = out(u, (const char *)decoded, length / 2);
done:
    free(decoded);
    return status;
}

static int uint_compare(const void *left, const void *right) {
    uint64_t a = *(const uint64_t *)left, b = *(const uint64_t *)right;
    return (a > b) - (a < b);
}

static int collections_sort_unique(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    struct fields in = input_words(s);
    uint64_t *values = NULL;
    size_t count = 0, capacity = 0;
    struct buffer result = {0};
    int status = 1;
    for (struct field field; (field = next_word(&in)).length;) {
        uint64_t value;
        if (read_uint(field, &value) || count == SIZE_MAX) goto done;
        uint64_t *grown = reserve(values, &capacity, count + 1, sizeof(*values));
        if (!grown) goto done;
        values = grown;
        values[count++] = value;
    }
    if (count) qsort(values, count, sizeof(*values), uint_compare);
    for (size_t i = 0; i < count; ++i) {
        if (i && values[i] == values[i - 1]) continue;
        if ((i && append(&result, " ", 1)) || append_uint(&result, values[i])) goto done;
    }
    status = 0;
done:
    free(values);
    return finish(&result, status, out, u);
}

static int boolean_value(struct field field) {
    if (equals(field, "true")) return 1;
    if (equals(field, "false")) return 0;
    return -1;
}

static int logic_postfix(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    size_t length = strlen(s);
    struct fields in = words((struct field){s, length});
    unsigned char *stack = malloc(length ? length : 1);
    if (!stack) return 1;
    size_t depth = 0;
    int status = 1;
    for (struct field field; (field = next_word(&in)).length;) {
        int literal = boolean_value(field);
        if (literal >= 0) {
            stack[depth++] = (unsigned char)literal;
        } else if (equals(field, "not")) {
            if (!depth) goto done;
            stack[depth - 1] ^= 1;
        } else {
            if (depth < 2) goto done;
            unsigned char right = stack[--depth];
            unsigned char *left = &stack[depth - 1];
            if (equals(field, "and")) *left &= right;
            else if (equals(field, "or")) *left |= right;
            else if (equals(field, "xor")) *left ^= right;
            else goto done;
        }
    }
    if (depth == 1) status = stack[0] ? out(u, "true", 4) : out(u, "false", 5);
done:
    free(stack);
    return status;
}

static int tensor_transpose(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    struct fields in = input_words(s);
    size_t rows, cols;
    if (next_size(&in, &rows) || next_size(&in, &cols) || !rows || !cols ||
        rows > SIZE_MAX / cols) return 1;
    size_t count = rows * cols;
    if (count > (size_t)(in.end - in.next) || count > SIZE_MAX / sizeof(uint64_t)) return 1;
    uint64_t *values = malloc(count * sizeof(*values));
    if (!values) return 1;
    struct buffer result = {0};
    int status = 1;
    for (size_t i = 0; i < count; ++i)
        if (read_uint(next_word(&in), &values[i])) goto done;
    if (next_word(&in).length) goto done;
    if (append_uint(&result, cols) || append(&result, " ", 1) ||
        append_uint(&result, rows)) goto done;
    for (size_t col = 0; col < cols; ++col)
        for (size_t row = 0; row < rows; ++row)
            if (append(&result, " ", 1) ||
                append_uint(&result, values[row * cols + col])) goto done;
    status = 0;
done:
    free(values);
    return finish(&result, status, out, u);
}

static int is_identifier_start(char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_';
}

static int valid_selector(struct field field) {
    struct fields in = words(field);
    struct field name = next_word(&in);
    if (!name.length || !is_identifier_start(name.data[0])) return 0;
    for (size_t i = 1; i < name.length; ++i) {
        char ch = name.data[i];
        if (!is_identifier_start(ch) && (ch < '0' || ch > '9')) return 0;
    }
    for (struct field arg; (arg = next_word(&in)).length;) {
        uint64_t value;
        if (boolean_value(arg) < 0 && (read_uint(arg, &value) || value > UINT32_MAX)) return 0;
    }
    return 1;
}

static int control_run_if(seq_context *c, const char *s, seq_sink out, void *u) {
    struct field condition, yes, no;
    if (split_line(&s, &condition) || split_line(&s, &yes) || split_line(&s, &no)) return 1;
    int branch = boolean_value(condition);
    if (branch < 0 || !valid_selector(yes) || !valid_selector(no)) return 1;
    struct field selected = branch ? yes : no;
    struct buffer request = {0};
    int status = append(&request, selected.data, selected.length) ||
                 append(&request, "\n", 1) || append(&request, s, strlen(s) + 1);
    if (!status) status = seq_core(c, "run", request.data, out, u);
    free(request.data);
    return status;
}

static int diagnostics_excerpt(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    struct field header;
    if (split_line(&s, &header)) return 1;
    struct fields in = words(header);
    size_t focus, radius;
    if (next_size(&in, &focus) || !focus || next_size(&in, &radius) ||
        next_word(&in).length || radius > SIZE_MAX - focus) return 1;
    size_t first = radius >= focus ? 1 : focus - radius;
    size_t last = focus + radius;
    struct buffer result = {0};
    size_t line = 0;
    int status = 0;
    while (*s && line < last) {
        ++line;
        struct field text;
        if (split_line(&s, &text)) {
            text = (struct field){s, strlen(s)};
            s += text.length;
        }
        if (line < first) continue;
        status = append(&result, line == focus ? "> " : "  ", 2) ||
                 append_uint(&result, line) || append(&result, " | ", 3) ||
                 append(&result, text.data, text.length) || append(&result, "\n", 1);
        if (status) break;
    }
    return finish(&result, status || line < focus, out, u);
}

struct graph_vertex { size_t head, distance; };
struct graph_edge { size_t destination, next; };

static int graph_distance(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    struct fields in = input_words(s);
    size_t count, source, target;
    if (next_size(&in, &count) || !count || count > 1000000 ||
        next_size(&in, &source) || source >= count ||
        next_size(&in, &target) || target >= count ||
        count > SIZE_MAX / sizeof(struct graph_vertex)) return 1;
    struct graph_vertex *vertices = malloc(count * sizeof(*vertices));
    size_t *queue = malloc(count * sizeof(*queue));
    struct graph_edge *edges = NULL;
    size_t edge_count = 0, edge_capacity = 0;
    int status = 1;
    if (!vertices || !queue) goto done;
    for (size_t i = 0; i < count; ++i)
        vertices[i] = (struct graph_vertex){SIZE_MAX, SIZE_MAX};
    for (struct field from; (from = next_word(&in)).length;) {
        uint64_t origin;
        size_t destination;
        if (read_uint(from, &origin) || origin >= count ||
            next_size(&in, &destination) || destination >= count || edge_count == SIZE_MAX) goto done;
        struct graph_edge *grown = reserve(edges, &edge_capacity, edge_count + 1, sizeof(*edges));
        if (!grown) goto done;
        edges = grown;
        edges[edge_count] = (struct graph_edge){destination, vertices[origin].head};
        vertices[origin].head = edge_count++;
    }
    vertices[source].distance = 0;
    queue[0] = source;
    for (size_t head = 0, tail = 1; head < tail; ++head) {
        size_t vertex = queue[head];
        if (vertex == target) break;
        for (size_t edge = vertices[vertex].head; edge != SIZE_MAX; edge = edges[edge].next) {
            size_t destination = edges[edge].destination;
            if (vertices[destination].distance != SIZE_MAX) continue;
            vertices[destination].distance = vertices[vertex].distance + 1;
            queue[tail++] = destination;
        }
    }
    size_t distance = vertices[target].distance;
    status = distance == SIZE_MAX ? out(u, "-1", 2) : emit_uint(out, u, distance);
done:
    free(edges);
    free(queue);
    free(vertices);
    return status;
}

/* The public C analysis bridge emits one JSON result. Read the numeric
 * top-level field before the nested uses object and avoid retaining the data. */
static int read_effect_count(void *user, const char *data, size_t length) {
    static const char key[] = ",\"effects\":";
    size_t key_length = sizeof(key) - 1;
    for (const char *p = data, *end = data + length; (size_t)(end - p) >= key_length; ++p) {
        if (memcmp(p, key, key_length)) continue;
        const char *start = p + key_length;
        const char *delimiter = memchr(start, ',', (size_t)(end - start));
        if (!delimiter) return 1;
        return read_uint((struct field){start, (size_t)(delimiter - start)}, user);
    }
    return 1;
}

static int effects_within(seq_context *c, const char *s, seq_sink out, void *u) {
    struct field header;
    uint64_t limit, effects;
    if (split_line(&s, &header) || read_uint(header, &limit)) return 1;
    if (seq_core(c, "analyze", s, read_effect_count, &effects)) return 1;
    return effects <= limit ? out(u, "true", 4) : out(u, "false", 5);
}

static int io_write_line(seq_context *c, const char *s, seq_sink out, void *u) {
    struct buffer line = {0};
    int status = append(&line, s, strlen(s)) || append(&line, "\n", 1);
    if (!status) status = seq_send(c, line.data, line.length);
    if (!status) status = emit_uint(out, u, line.length);
    free(line.data);
    return status;
}

static FILE *open_regular_file(const char *path) {
#ifdef _WIN32
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (count <= 0 || (size_t)count > SIZE_MAX / sizeof(wchar_t)) return NULL;
    wchar_t *wide = malloc((size_t)count * sizeof(*wide));
    if (!wide) return NULL;
    int valid = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count);
    HANDLE handle = valid ? CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE |
                                        FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
    free(wide);
    if (handle == INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        CloseHandle(handle);
        return NULL;
    }
    int fd = _open_osfhandle((intptr_t)handle, _O_RDONLY | _O_BINARY);
    if (fd < 0) {
        CloseHandle(handle);
        return NULL;
    }
    FILE *file = _fdopen(fd, "rb");
    if (!file) _close(fd);
#else
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return NULL;
    struct stat info;
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) {
        close(fd);
        return NULL;
    }
    FILE *file = fdopen(fd, "rb");
    if (!file) close(fd);
#endif
    return file;
}

static int fs_read(seq_context *c, const char *s, seq_sink out, void *u) {
    (void)c;
    struct field header;
    uint64_t limit;
    if (split_line(&s, &header) || !*s || read_uint(header, &limit) ||
        limit > 16u * 1024u * 1024u || limit >= SIZE_MAX) return 1;
    FILE *file = open_regular_file(s);
    if (!file) return 1;
    struct buffer result = {0};
    char chunk[4096];
    int status = 0;
    for (;;) {
        size_t remaining = (size_t)limit - result.length + 1;
        size_t want = remaining < sizeof(chunk) ? remaining : sizeof(chunk);
        size_t got = fread(chunk, 1, want, file);
        status = ferror(file) || got == remaining || append(&result, chunk, got);
        if (status || got < want) break;
    }
    if (fclose(file)) status = 1;
    return finish(&result, status, out, u);
}

int seq_register_stdlib(seq_context *c){
    static const struct {const char *name;seq_native fn;} exports[]={
        {"std.meta.parse",serialize},{"std.meta.function",meta_function},{"std.meta.fragment",meta_fragment},{"std.meta.send",meta_send},
        {"std.sink.write",sink},{"std.verify.check",verify},{"std.serialize.encode",serialize},
        {"std.deserialize.decode",serialize},{"std.analysis.facts",analyze},{"std.rewrite.fold",rewrite},
        {"std.target.compile",compile},{"std.schedule.list",schedule},{"std.eval.run",run},
        {"std.symbols.list",symbols},{"std.interop.list",externals},{"std.cfg.edges",cfg},
        {"std.linear.resources",resources},{"std.type.layout",layout},{"std.memory.allocate",alloc},
        {"std.memory.release",release},{"std.memory.used",used},{"std.memory.read",readmem},{"std.memory.write",writemem},
        {"std.version.get",version},{"std.library.list",libraries},{"std.text.length",text_length},
        {"std.math.sum",math_sum},{"std.bits.popcount",popcount},
        {"std.text.utf8_length",text_utf8_length},{"std.text.trim",text_trim},
        {"std.memory.copy",copymem},{"std.memory.align_up",alignmem},
        {"std.string.replace", string_replace},
        {"std.bytes.hex_encode", bytes_hex_encode}, {"std.bytes.hex_decode", bytes_hex_decode},
        {"std.collections.sort_unique", collections_sort_unique},
        {"std.logic.postfix", logic_postfix}, {"std.tensor.transpose", tensor_transpose},
        {"std.control.run_if", control_run_if}, {"std.diagnostics.excerpt", diagnostics_excerpt},
        {"std.graph.distance", graph_distance}, {"std.effects.within", effects_within},
        {"std.io.write_line", io_write_line}, {"std.fs.read", fs_read}
    };
    size_t i;for(i=0;i<sizeof(exports)/sizeof(exports[0]);++i)if(seq_register(c,exports[i].name,exports[i].fn))return 1;
    return 0;
}
