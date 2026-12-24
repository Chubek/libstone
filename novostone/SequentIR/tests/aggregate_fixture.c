#include "aggregate_fixture.h"

static uint32_t calls;

AGGREGATE_EXPORT fixture_pair seq_aggregate_shift(uint32_t increment, fixture_pair pair, uint8_t flip) {
    ++calls;
    pair.word += increment;
    pair.flag ^= flip;
    return pair;
}

AGGREGATE_EXPORT fixture_record seq_aggregate_combine(fixture_pair pair, fixture_vector offset,
                                                      fixture_record record) {
    ++calls;
    record.pair.word += pair.word;
    record.pair.flag ^= pair.flag;
    record.vector.x += offset.x;
    record.vector.y -= offset.y;
    record.scale *= (float)offset.x;
    record.stamp += pair.word;
    if(record.prefix == 255)record.pair.flag = 2;
    return record;
}

AGGREGATE_EXPORT fixture_flag seq_aggregate_flag(void) {
    fixture_flag result = {1};
    return result;
}

AGGREGATE_EXPORT uint32_t seq_aggregate_calls(void) {
    return calls;
}

AGGREGATE_EXPORT float seq_aggregate_scale(fixture_record record) {
    return record.scale;
}

AGGREGATE_EXPORT void seq_aggregate_consume(fixture_pair pair) {
    calls += pair.word;
}

#ifdef SEQUENTIR_AGGREGATE_FIXTURE_MODULE
SEQ_EXTENSION_EXPORT const seq_extension_v1 *seq_extension_query_v1(void) {
    static const seq_extension_v1 extension = {
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "aggregate_fixture",
        0, NULL, NULL, NULL
    };
    return &extension;
}
#endif
