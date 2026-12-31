/* Match event action and modalias against a device rule.
 * See manual/mulib-devrules.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DEVRULES_H
#define MULIB_DEVRULES_H
#include "detail/mulib-distro-core.h"
#include "mulib-modalias.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_devrules(const char *action,const char *alias,const char *rule_action,const char *rule_alias) {
return action&&alias&&rule_action&&rule_alias&&(!strcmp(rule_action,"*")||!strcmp(action,rule_action))&&mulib_modalias(rule_alias,alias);
}
#ifdef __cplusplus
}
#endif
#endif
