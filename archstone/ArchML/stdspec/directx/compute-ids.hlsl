RWBuffer<uint> output : register(u0);

[numthreads(2, 2, 2)]
void main(uint3 dispatch : SV_DispatchThreadID, uint3 group : SV_GroupID,
          uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    output[dispatch.x] = group.y + local.z + index;
}
