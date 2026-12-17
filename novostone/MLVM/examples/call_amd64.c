#include <stdint.h>

extern int64_t mlvm_demo_sum(int64_t first, int64_t second);

int64_t mlvm_demo_adjust(int64_t sum)
{
    return sum * 2 - 4;
}

int main(void)
{
    if (mlvm_demo_sum(10, 13) != 42 || mlvm_demo_sum(-13, 5) != -20)
        return 1;
    return 0;
}
