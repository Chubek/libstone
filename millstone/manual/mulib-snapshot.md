# mulib-snapshot

Encode and validate versioned byte snapshots with a CRC32 integrity field.

CRC protects against accidental corruption, not malicious tampering. Header is a host struct, not a wire format.

## API

```c
typedef struct {uint64_t revision;uint32_t length,crc;} mulib_snapshot_header;
uint32_t mulib_snapshot_crc(const uint8_t *p,size_t n);
int mulib_snapshot_make(uint64_t revision,const uint8_t *p,size_t n,mulib_snapshot_header *out);
int mulib_snapshot_valid(mulib_snapshot_header h,const uint8_t *p,size_t n);
```

Define `MULIB_IMPL_SNAPSHOT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
