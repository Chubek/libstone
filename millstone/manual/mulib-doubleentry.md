# mulib-doubleentry

Verify balanced debit and credit entries in one currency.



## API

```c
typedef struct {uint64_t account;uint32_t debit,credit;} mulib_doubleentry_entry;
int mulib_doubleentry_balanced(const mulib_doubleentry_entry *entries,size_t n);
```

Define `MULIB_IMPL_DOUBLEENTRY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
