/* Validate SPI transfer descriptors and compute clocked duration.
 * Define MULIB_IMPL_SPI in exactly one C translation unit.
 * See manual/mulib-spi.md for scope and ownership.
 */
#ifndef MULIB_SPI_H
#define MULIB_SPI_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint32_t hz;uint8_t mode,bits;size_t words;const void *tx;void *rx;} mulib_spi_transfer;
int mulib_spi_duration(const mulib_spi_transfer *t,uint64_t *ns);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SPI) && !defined(MULIB_SPI_IMPLEMENTED)
#define MULIB_SPI_IMPLEMENTED
int mulib_spi_duration(const mulib_spi_transfer *t,uint64_t *ns){
    if(!t||!ns||!t->hz||t->mode>3||!t->bits||t->bits>32||!t->words||(!t->tx&&!t->rx)||t->words>UINT64_MAX/((uint64_t)t->bits*1000000000))return 0;
    uint64_t v=(uint64_t)t->words*t->bits*1000000000;
    *ns=v/t->hz+(v%t->hz!=0);
    return 1;
}
#endif
