# mulib-escrowcounter

Unique terminal grants with cumulative spending and explicit fenced closure.

Branch authority model. Caller durably enforces issuance and terminal spending; fenced is trusted evidence, not a network consensus mechanism.

## API

```c
typedef struct {uint64_t id,limit,spent;int closed;} mulib_escrowcounter_grant;
typedef struct {uint64_t free_rights;mulib_escrowcounter_grant *grants;size_t n,cap;} mulib_escrowcounter_state;
int mulib_escrowcounter_issue(mulib_escrowcounter_state *s,uint64_t id,uint64_t amount);
int mulib_escrowcounter_observe(mulib_escrowcounter_state *s,uint64_t id,uint64_t cumulative);
int mulib_escrowcounter_close(mulib_escrowcounter_state *s,uint64_t id,uint64_t final_spent,int fenced);
```

Define `MULIB_IMPL_ESCROWCOUNTER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
