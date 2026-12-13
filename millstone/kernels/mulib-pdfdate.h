/** @file mulib-pdfdate.h
 * @brief Parse and format a bounded subset of PDF date strings.
 * Define MULIB_IMPL_PDFDATE and MULIB_IMPL_TYPECORE once.
 * See manual/mulib-pdfdate.md for the grammar and limitations.
 */
#ifndef MULIB_PDFDATE_H
#define MULIB_PDFDATE_H
#include "mulib-typecore.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum mulib_pdfdate_zone {
    MULIB_PDFDATE_ZONE_UNSPECIFIED = 0,
    MULIB_PDFDATE_ZONE_UTC,
    MULIB_PDFDATE_ZONE_PLUS,
    MULIB_PDFDATE_ZONE_MINUS
} mulib_pdfdate_zone_t;

/* precision: 1=year, 2=month, 3=day, 4=hour, 5=minute, 6=second */
typedef struct mulib_pdfdate {
    unsigned year, month, day, hour, minute, second;
    unsigned precision;
    mulib_pdfdate_zone_t zone;
    unsigned zone_hour, zone_minute;
} mulib_pdfdate_t;

int mulib_pdfdate_parse(const char *text, size_t length, mulib_pdfdate_t *out);
int mulib_pdfdate_format(const mulib_pdfdate_t *date, mulib_typecore_buf_t *out);

#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PDFDATE) && !defined(MULIB_PDFDATE_H_IMPLEMENTED)
#define MULIB_PDFDATE_H_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif

static int mulib_pdfdate_valid_(const mulib_pdfdate_t *d)
{
    static const unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned maxday;
    if (!d || d->year < 1 || d->year > 9999 ||
        d->precision < 1 || d->precision > 6 ||
        d->month < 1 || d->month > 12) return 0;
    maxday = days[d->month - 1];
    if (d->month == 2 && d->year % 4 == 0 &&
        (d->year % 100 != 0 || d->year % 400 == 0)) ++maxday;
    if (d->day < 1 || d->day > maxday || d->hour > 23 ||
        d->minute > 59 || d->second > 59) return 0;
    if ((d->precision < 2 && d->month != 1) ||
        (d->precision < 3 && d->day != 1) ||
        (d->precision < 4 && d->hour != 0) ||
        (d->precision < 5 && d->minute != 0) ||
        (d->precision < 6 && d->second != 0)) return 0;
    if (d->zone != MULIB_PDFDATE_ZONE_UNSPECIFIED &&
        d->zone != MULIB_PDFDATE_ZONE_UTC &&
        d->zone != MULIB_PDFDATE_ZONE_PLUS &&
        d->zone != MULIB_PDFDATE_ZONE_MINUS) return 0;
    if (d->zone_hour > 23 || d->zone_minute > 59) return 0;
    if ((d->zone == MULIB_PDFDATE_ZONE_UNSPECIFIED ||
         d->zone == MULIB_PDFDATE_ZONE_UTC) &&
        (d->zone_hour || d->zone_minute)) return 0;
    return 1;
}

static int mulib_pdfdate_number_(const char *s, size_t n, size_t *at,
                                 unsigned width, unsigned *out)
{
    unsigned v = 0, i;
    if (*at > n || width > n - *at) return 0;
    for (i = 0; i < width; ++i) {
        unsigned char c = (unsigned char)s[*at + i];
        if (c < '0' || c > '9') return 0;
        v = v * 10 + (unsigned)(c - '0');
    }
    *at += width;
    *out = v;
    return 1;
}

int mulib_pdfdate_parse(const char *s, size_t n, mulib_pdfdate_t *out)
{
    mulib_pdfdate_t d = {0};
    unsigned *fields[5];
    size_t i = 0;
    unsigned k;
    if (!s || !out) return 0;
    d.month = d.day = 1;
    if (n >= 2 && s[0] == 'D' && s[1] == ':') i = 2;
    if (!mulib_pdfdate_number_(s, n, &i, 4, &d.year)) return 0;
    d.precision = 1;
    fields[0] = &d.month; fields[1] = &d.day; fields[2] = &d.hour;
    fields[3] = &d.minute; fields[4] = &d.second;
    for (k = 0; k < 5 && i < n && s[i] >= '0' && s[i] <= '9'; ++k) {
        if (!mulib_pdfdate_number_(s, n, &i, 2, fields[k])) return 0;
        ++d.precision;
    }
    if (i < n) {
        char z = s[i++];
        if (z == 'Z') d.zone = MULIB_PDFDATE_ZONE_UTC;
        else if (z == '+' || z == '-') {
            d.zone = z == '+' ? MULIB_PDFDATE_ZONE_PLUS : MULIB_PDFDATE_ZONE_MINUS;
            if (!mulib_pdfdate_number_(s, n, &i, 2, &d.zone_hour)) return 0;
            if (i < n) {
                if (s[i++] != '\'' ||
                    !mulib_pdfdate_number_(s, n, &i, 2, &d.zone_minute)) return 0;
                if (i < n && s[i] == '\'') ++i;
            }
        } else return 0;
    }
    if (i != n || !mulib_pdfdate_valid_(&d)) return 0;
    *out = d;
    return 1;
}

static void mulib_pdfdate_two_(char *s, size_t *at, unsigned v)
{
    s[(*at)++] = (char)('0' + v / 10);
    s[(*at)++] = (char)('0' + v % 10);
}

int mulib_pdfdate_format(const mulib_pdfdate_t *d, mulib_typecore_buf_t *out)
{
    char s[24];
    size_t n = 0;
    if (!out || !mulib_pdfdate_valid_(d)) return 0;
    s[n++] = 'D'; s[n++] = ':';
    mulib_pdfdate_two_(s, &n, d->year / 100);
    mulib_pdfdate_two_(s, &n, d->year % 100);
    if (d->precision >= 2) mulib_pdfdate_two_(s, &n, d->month);
    if (d->precision >= 3) mulib_pdfdate_two_(s, &n, d->day);
    if (d->precision >= 4) mulib_pdfdate_two_(s, &n, d->hour);
    if (d->precision >= 5) mulib_pdfdate_two_(s, &n, d->minute);
    if (d->precision >= 6) mulib_pdfdate_two_(s, &n, d->second);
    if (d->zone == MULIB_PDFDATE_ZONE_UTC) s[n++] = 'Z';
    else if (d->zone == MULIB_PDFDATE_ZONE_PLUS || d->zone == MULIB_PDFDATE_ZONE_MINUS) {
        s[n++] = d->zone == MULIB_PDFDATE_ZONE_PLUS ? '+' : '-';
        mulib_pdfdate_two_(s, &n, d->zone_hour);
        s[n++] = '\'';
        mulib_pdfdate_two_(s, &n, d->zone_minute);
        s[n++] = '\'';
    }
    return mulib_typecore_append(out, s, n);
}
#ifdef __cplusplus
}
#endif
#endif
