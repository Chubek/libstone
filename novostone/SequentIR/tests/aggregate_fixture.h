#ifndef SEQUENTIR_AGGREGATE_FIXTURE_H
#define SEQUENTIR_AGGREGATE_FIXTURE_H

#include "sequentir/extension.h"

#ifdef SEQUENTIR_AGGREGATE_FIXTURE_MODULE
#define AGGREGATE_EXPORT SEQ_EXTENSION_EXPORT
#else
#define AGGREGATE_EXPORT
#endif

typedef struct fixture_pair {
    uint8_t flag;
    uint32_t word;
} fixture_pair;

typedef struct fixture_vector {
    double x;
    double y;
} fixture_vector;

typedef struct fixture_record {
    uint8_t prefix;
    fixture_pair pair;
    fixture_vector vector;
    float scale;
    uint64_t stamp;
} fixture_record;

typedef struct fixture_flag { uint8_t value; } fixture_flag;

AGGREGATE_EXPORT fixture_pair seq_aggregate_shift(uint32_t, fixture_pair, uint8_t);
AGGREGATE_EXPORT fixture_record seq_aggregate_combine(fixture_pair, fixture_vector, fixture_record);
AGGREGATE_EXPORT fixture_flag seq_aggregate_flag(void);
AGGREGATE_EXPORT uint32_t seq_aggregate_calls(void);
AGGREGATE_EXPORT float seq_aggregate_scale(fixture_record);
AGGREGATE_EXPORT void seq_aggregate_consume(fixture_pair);

#endif
