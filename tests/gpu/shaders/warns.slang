// A module with a warning (a float made an int), and a function to import (tests/gpu/test_disk_cache.cc, "programs").
[[vk::binding(0, 0)]] RWStructuredBuffer<int> result;

int rounded(float x)
{
    int y = x;
    return y;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void warnsMain(uint3 at : SV_DispatchThreadID)
{
    result[at.x] = rounded(float(at.x) * 0.5);
}
