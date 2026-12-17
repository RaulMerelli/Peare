static __attribute__((noinline)) int branch_target(int value)
{
    return value * 7 + 11;
}

int filter_payload(int value)
{
    int total = branch_target(value + 17);
    if (total > value) total += branch_target(total - 3);
    return total + branch_target(value * 5);
}
