# mulib-retail-markdown

Select best contribution from enumerated price and predicted sales scenarios.

Scenario evaluation; claimed demand response is supplied externally.

## API

```c
typedef struct {uint32_t price,units;} mulib_retail_markdown_candidate;
int mulib_retail_markdown_choose(const mulib_retail_markdown_candidate *c,size_t n,uint32_t stock,uint32_t unit_cost,uint32_t waste_cost,size_t *best,int64_t *value);
```

Define `MULIB_IMPL_RETAIL_MARKDOWN` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
