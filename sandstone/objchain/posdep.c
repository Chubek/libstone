#include "objchain.h"
#include <ar.h>
#include <stdlib.h>
#include <string.h>

/* A GNU archive's index maps symbol names to member header offsets. Keep the
 * index and selected members separate: later inputs never reopen an earlier
 * archive, and unused members need not be supported ELF objects. */
static int member_data(const OcBytes *archive, size_t offset, OcBytes *member)
{
    struct ar_hdr header;
    if (!oc_range(archive->n, offset, sizeof header))
        return -1;
    memcpy(&header, archive->p + offset, sizeof header);
    if (memcmp(header.ar_fmag, ARFMAG, sizeof header.ar_fmag))
        return -1;
    const char *digits = header.ar_size;
    size_t size = 0, i = 0;
    if (digits[0] < '0' || digits[0] > '9')
        return -1;
    for (; i < sizeof header.ar_size && digits[i] >= '0' && digits[i] <= '9'; ++i) {
        size = size * 10 + (digits[i] - '0');
        if (size > OC_MAX)
            return -1;
    }
    for (; i < sizeof header.ar_size; ++i)
        if (digits[i] != ' ')
            return -1;
    offset += sizeof header;
    if (!oc_range(archive->n, offset, size + (size & 1)))
        return -1;
    *member = (OcBytes){.p = archive->p + offset, .n = size};
    return 0;
}

static uint64_t read_index_word(const unsigned char *p, size_t width)
{
    uint64_t word = 0;
    for (size_t i = 0; i < width; ++i)
        word = (word << 8) | p[i];
    return word;
}

static size_t member_index(const OcArchive *archive, uint64_t offset)
{
    size_t low = 0, high = archive->member_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (archive->members[mid] < offset)
            low = mid + 1;
        else
            high = mid;
    }
    return low < archive->member_count && archive->members[low] == offset
           ? low : archive->member_count;
}

int oc_archive_open(OcArchive *archive, const OcBytes *bytes, const char *path, OcError *error)
{
    if(bytes->n<SARMAG || memcmp(bytes->p,ARMAG,SARMAG))
        return oc_error(error,"%s: expected ordinary GNU archive",path);
    archive->bytes = *bytes;
    OcBytes index = {0};
    size_t width = 0;
    for (size_t offset = SARMAG; offset < bytes->n; ) {
        OcBytes member;
        if (member_data(bytes, offset, &member))
            goto malformed;
        const unsigned char *header = bytes->p + offset;
        if (!memcmp(header, "/ ", 2) || !memcmp(header, "/SYM64/ ", 8)) {
            if (width)
                goto malformed;
            width = header[1] == ' ' ? 4 : 8;
            index = member;
        } else if (memcmp(header, "// ", 3)) {
            void *members = oc_reserve(archive->members, &archive->member_capacity,
                                       archive->member_count + 1, sizeof *archive->members, error);
            if (!members)
                return -1;
            archive->members = members;
            archive->members[archive->member_count++] = offset;
        }
        offset += sizeof(struct ar_hdr) + member.n + (member.n & 1);
    }
    if (!width) {
        if (archive->member_count)
            return oc_error(error, "%s: native linking requires a GNU archive index (run ar s)", path);
        return 0;
    }
    if (index.n < width)
        goto malformed;
    uint64_t count = read_index_word(index.p, width);
    if (count > index.n / width - 1 || count > OC_MAX / sizeof *archive->symbols)
        goto malformed;
    if (!count)
        return 0;
    archive->symbols = calloc((size_t)count, sizeof *archive->symbols);
    if (!archive->symbols)
        return oc_error(error, "out of memory");
    archive->symbol_count = (size_t)count;
    const unsigned char *names = index.p + width * (archive->symbol_count + 1);
    const unsigned char *end = index.p + index.n;
    for (size_t i = 0; i < archive->symbol_count; ++i) {
        const unsigned char *terminator = memchr(names, 0, (size_t)(end - names));
        size_t member = member_index(archive, read_index_word(index.p + width * (i + 1), width));
        if (!terminator || terminator == names || member == archive->member_count)
            goto malformed;
        archive->symbols[i] = (OcArchiveSymbol){(const char *)names, member};
        names = terminator + 1;
    }
    return 0;

malformed:
    return oc_error(error, "%s: malformed GNU archive", path);
}

int oc_archive_member(const OcArchive *archive, size_t member, OcBytes *bytes)
{
    return member>=archive->member_count?-1:member_data(&archive->bytes, archive->members[member], bytes);
}

void oc_archive_free(OcArchive *archive)
{
    free(archive->symbols);
    free(archive->members);
}
