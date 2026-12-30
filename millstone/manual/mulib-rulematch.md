# mulib-rulematch

Evaluate conjunction of signed integer field predicates.



## API

```c
typedef enum {mulib_rulematch_EQ,mulib_rulematch_NE,mulib_rulematch_LT,mulib_rulematch_LE,mulib_rulematch_GT,mulib_rulematch_GE} mulib_rulematch_op;
typedef struct {size_t field;mulib_rulematch_op op;int64_t value;} mulib_rulematch_pred;
int mulib_rulematch_eval(const mulib_rulematch_pred *p,size_t n,const int64_t *fields,size_t nf,int *matched);
```

Define `MULIB_IMPL_RULEMATCH` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
