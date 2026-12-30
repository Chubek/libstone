#define MULIB_IMPL_WORKFLOW
#include "mulib-workflow.h"
#include <assert.h>
int main(void) {
mulib_workflow_rule r[]={{1,2,3},{3,4,5}};uint32_t s=1;assert(mulib_workflow_step(r,2,&s,2)&&s==3);assert(!mulib_workflow_step(r,2,&s,2));
return 0;
}
