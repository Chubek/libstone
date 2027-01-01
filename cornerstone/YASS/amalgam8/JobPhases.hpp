#ifndef AMALGAM8_YASSJobPhases_HPP
#define AMALGAM8_YASSJobPhases_HPP
#if (defined(__cplusplus) && __cplusplus >= 201703L) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L)
#define AMALGAM8_YASSJobPhases_UNUSED [[maybe_unused]]
#elif defined(__GNUC__) || defined(__clang__)
#define AMALGAM8_YASSJobPhases_UNUSED __attribute__((__unused__))
#else
#define AMALGAM8_YASSJobPhases_UNUSED
#endif
typedef enum yass_phase {
    YASS_PHASE_PARSE,
    YASS_PHASE_SYNTHESIZE,
    YASS_PHASE_VERIFY,
    YASS_PHASE_EMIT,
    YASS_PHASE_COMPLETE,
} yass_phase;
AMALGAM8_YASSJobPhases_UNUSED static inline yass_phase yass_phase_after(yass_phase phase);
AMALGAM8_YASSJobPhases_UNUSED static inline yass_phase yass_phase_after(yass_phase phase) {
    if ((phase == YASS_PHASE_PARSE)) {
        return YASS_PHASE_SYNTHESIZE;
    }
    if ((phase == YASS_PHASE_SYNTHESIZE)) {
        return YASS_PHASE_VERIFY;
    }
    if ((phase == YASS_PHASE_VERIFY)) {
        return YASS_PHASE_EMIT;
    }
    if ((phase == YASS_PHASE_EMIT)) {
        return YASS_PHASE_COMPLETE;
    }
    return phase;
}
#undef AMALGAM8_YASSJobPhases_UNUSED
#endif /* AMALGAM8_YASSJobPhases_HPP */
