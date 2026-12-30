# mulib-payattempt

Payment attempt state machine with explicit unknown and reversal pathways.

No gateway calls or payment handling. Persist stable provider references in the host.

## API

```c
typedef enum {mulib_payattempt_PENDING,mulib_payattempt_UNKNOWN,mulib_payattempt_APPROVED,mulib_payattempt_DECLINED,mulib_payattempt_COMMITTED,mulib_payattempt_REVERSED} mulib_payattempt_phase;
int mulib_payattempt_transition(mulib_payattempt_phase *p,mulib_payattempt_phase next);
```

Define `MULIB_IMPL_PAYATTEMPT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
