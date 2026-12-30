# mulib-versionvector

Track maximum observed generation and sequence per fixed member.



## API

```c
typedef struct {uint64_t epoch,seq;} mulib_versionvector_version;
int mulib_versionvector_observe(mulib_versionvector_version *v,size_t n,size_t member,mulib_versionvector_version incoming);
```

Define `MULIB_IMPL_VERSIONVECTOR` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
