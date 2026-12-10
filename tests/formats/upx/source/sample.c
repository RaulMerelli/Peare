/* SPDX-License-Identifier: MIT */
int main(void)
{
    volatile unsigned value = 0x50454152u;
    return (int)(value & 0x7fu);
}
