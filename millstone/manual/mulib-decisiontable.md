# mulib-decisiontable

First-match decision table with bitmask conditions.



## API

```c
typedef struct {uint64_t required,forbidden;int32_t action;} mulib_decisiontable_rule;
int mulib_decisiontable_eval(const mulib_decisiontable_rule *r,size_t n,uint64_t facts,int32_t *action);
```

Define `MULIB_IMPL_DECISIONTABLE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
