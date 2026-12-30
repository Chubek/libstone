# mulib-lease

Local lease issuance with monotonically increasing fencing tokens.

Single authoritative clock; resource writers must enforce fencing. No distributed election.

## API

```c
typedef struct {uint64_t owner,until,fence;} mulib_lease_state;
int mulib_lease_acquire(mulib_lease_state *s,uint64_t owner,uint64_t now,uint64_t duration);
int mulib_lease_valid(const mulib_lease_state *s,uint64_t owner,uint64_t fence,uint64_t now);
```

Define `MULIB_IMPL_LEASE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
