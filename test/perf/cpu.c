/* CPU performance comparison for ordinary cc65 (-t apple2) and the
** 65816 apple2gs target.  The same source is compiled both ways.
**
** main brackets every kernel with mark(), which stores one byte at
** $03E0.  The first interval (mark 0 to mark 1) is empty so the
** harness can subtract the marker itself.  Kernel i runs between
** mark i+1 and mark i+2.  Each kernel then writes an unsigned long
** checksum at $0300 + 4*i.  Checksums must match across the two
** builds; float and long long are not available on this compiler.
**
** Counts are sized so a kernel is a few hundred thousand 2.8 MHz
** clocks on the 6502 build.  Tables are static so the work is not a
** compile-time constant.
*/

extern void mark(unsigned char id);
extern int leaf_add(int a, int b);

#define REP_ADD      80
#define REP_LOGIC    40
#define REP_MUL      80
#define REP_DIV      20
#define REP_INDEX    80
#define REP_CALL     80
#define REP_BRANCH   60
#define REP_MEM      24
#define REP_SWITCH  200
#define REP_ADD32   150
#define REP_MUL32    24
#define REP_DIV32     6
#define REP_FIX       8
#define REP_POLY      6

static const unsigned int k_add[16] = {
    3, 17, 100, 250, 1000, 4096, 7, 99,
    42, 255, 1024, 13, 77, 640, 2, 511
};

static const int k_mul_a[8] = { 3, -5, 12, -1, 20, 7, -8, 15 };
static const int k_mul_b[8] = { 9, 4, -3, 100, 6, -2, 11, 8 };

static const int k_div_n[8] = { 1000, -1000, 32767, -32767, 50, -3, 7, 255 };
static const int k_div_d[8] = { 7, 3, 10, 10, -2, 2, 3, 5 };

static const unsigned char k_idx[16] = {
    0, 3, 15, 1, 8, 2, 14, 7, 4, 9, 5, 12, 6, 11, 10, 13
};

static const unsigned char k_mem[32] = {
    1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 4, 6, 9, 10,
    12, 14, 16, 18, 20, 22, 24, 26, 28, 30, 32, 40, 48, 56, 64, 72
};

static const unsigned char k_sw[8] = { 0, 1, 2, 3, 4, 5, 6, 9 };

static const unsigned long k_long[8] = {
    3UL, 100000UL, 65535UL, 65536UL,
    1000000UL, 7UL, 4095UL, 123456789UL
};

static const unsigned long k_ldiv_n[8] = {
    100000UL, 65536UL, 4000000000UL, 123456789UL,
    999999UL, 17UL, 305419896UL, 2147483648UL
};
static const unsigned long k_ldiv_d[8] = {
    7UL, 3UL, 1000UL, 12345UL, 99UL, 2UL, 65535UL, 1024UL
};

/* Q16.16 samples inside a range the 32-bit partial-product multiply holds. */
static const long k_fix_a[8] = {
    65536L, -65536L, 32768L, 98304L, 16384L, -32768L, 131072L, 4096L
};
static const long k_fix_b[8] = {
    65536L, 32768L, -65536L, 16384L, 131072L, 98304L, -4096L, 65536L
};

static const long k_poly_x[4] = { 0L, 16384L, 32768L, 65536L };

static unsigned char mem_dst[32];

static volatile unsigned long * const results =
    (volatile unsigned long *)0x0300;

/* 16.16 multiply from 16-bit partial products.  No 64-bit type. */
static long fix_mul(long a, long b)
{
    unsigned long ua;
    unsigned long ub;
    unsigned int a_lo;
    unsigned int a_hi;
    unsigned int b_lo;
    unsigned int b_hi;
    unsigned long lo;
    unsigned long mid1;
    unsigned long mid2;
    unsigned long hi;
    long r;
    unsigned char neg;

    neg = 0;
    if (a < 0) {
        neg = 1;
        a = -a;
    }
    if (b < 0) {
        neg = (unsigned char)(neg ^ 1);
        b = -b;
    }
    ua = (unsigned long)a;
    ub = (unsigned long)b;
    a_lo = (unsigned int)ua;
    a_hi = (unsigned int)(ua >> 16);
    b_lo = (unsigned int)ub;
    b_hi = (unsigned int)(ub >> 16);
    lo = (unsigned long)a_lo * (unsigned long)b_lo;
    mid1 = (unsigned long)a_lo * (unsigned long)b_hi;
    mid2 = (unsigned long)a_hi * (unsigned long)b_lo;
    hi = (unsigned long)a_hi * (unsigned long)b_hi;
    r = (long)((hi << 16) + mid1 + mid2 + (lo >> 16));
    if (neg) {
        r = -r;
    }
    return r;
}

static long horner(long x)
{
    /* ((0.5*x - 0.25)*x + 0.75)*x + 0.1 in Q16.16. */
    long y;

    y = fix_mul(32768L, x);
    y = fix_mul(y + -16384L, x);
    y = fix_mul(y + 49152L, x);
    return y + 6554L;
}

static unsigned long bench_add16(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;

    acc = 0;
    for (n = 0; n < REP_ADD; ++n) {
        for (i = 0; i < 16; ++i) {
            acc = (unsigned int)(acc + k_add[i]);
        }
    }
    return acc;
}

static unsigned long bench_logic16(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;

    acc = 0x5A5A;
    for (n = 0; n < REP_LOGIC; ++n) {
        for (i = 0; i < 16; ++i) {
            acc = (unsigned int)(acc ^ k_add[i]);
            acc = (unsigned int)((acc << 1) | (acc >> 15));
            acc = (unsigned int)(acc + (n & 15));
        }
    }
    return acc;
}

static unsigned long bench_mul16(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;
    int p;

    acc = 0;
    for (n = 0; n < REP_MUL; ++n) {
        for (i = 0; i < 8; ++i) {
            p = (int)(k_mul_a[i] * k_mul_b[i]);
            acc = (unsigned int)(acc + (unsigned int)p);
        }
    }
    return acc;
}

static unsigned long bench_div16(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;
    int q;

    acc = 0;
    for (n = 0; n < REP_DIV; ++n) {
        for (i = 0; i < 8; ++i) {
            q = (int)(k_div_n[i] / k_div_d[i]);
            acc = (unsigned int)(acc + (unsigned int)q);
            q = (int)(k_div_n[i] % k_div_d[i]);
            acc = (unsigned int)(acc + (unsigned int)q);
        }
    }
    return acc;
}

static unsigned long bench_index(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;

    acc = 0;
    for (n = 0; n < REP_INDEX; ++n) {
        for (i = 0; i < 16; ++i) {
            acc = (unsigned int)(acc + k_add[k_idx[i]]);
        }
    }
    return acc;
}

static unsigned long bench_call(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;

    acc = 0;
    for (n = 0; n < REP_CALL; ++n) {
        for (i = 0; i < 16; ++i) {
            acc = (unsigned int)(acc + (unsigned int)leaf_add((int)k_add[i], (int)(n & 15)));
        }
    }
    return acc;
}

static unsigned long bench_branch(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;
    unsigned int v;

    acc = 0;
    for (n = 0; n < REP_BRANCH; ++n) {
        for (i = 0; i < 16; ++i) {
            v = k_add[i];
            if (v & 1) {
                acc = (unsigned int)(acc + v);
            } else if (v > 1000) {
                acc = (unsigned int)(acc - (v >> 2));
            } else {
                acc = (unsigned int)(acc ^ v);
            }
        }
    }
    return acc;
}

static unsigned long bench_mem(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;

    acc = 0;
    for (n = 0; n < REP_MEM; ++n) {
        for (i = 0; i < 32; ++i) {
            mem_dst[i] = k_mem[i];
        }
        for (i = 0; i < 32; ++i) {
            acc = (unsigned int)(acc + mem_dst[i]);
        }
    }
    return acc;
}

static unsigned long bench_switch(void)
{
    unsigned int n;
    unsigned int i;
    unsigned int acc;
    unsigned char k;

    acc = 0;
    for (n = 0; n < REP_SWITCH; ++n) {
        for (i = 0; i < 8; ++i) {
            k = k_sw[i];
            switch (k) {
            case 0:
                acc = (unsigned int)(acc + 1);
                break;
            case 1:
                acc = (unsigned int)(acc + 2);
                break;
            case 2:
                acc = (unsigned int)(acc + 4);
                break;
            case 3:
                acc = (unsigned int)(acc + 8);
                break;
            case 4:
                acc = (unsigned int)(acc + 16);
                break;
            case 5:
                acc = (unsigned int)(acc + 32);
                break;
            case 6:
                acc = (unsigned int)(acc + 64);
                break;
            default:
                acc = (unsigned int)(acc + 128);
                break;
            }
        }
    }
    return acc;
}

static unsigned long bench_add32(void)
{
    unsigned int n;
    unsigned int i;
    unsigned long acc;

    acc = 0;
    for (n = 0; n < REP_ADD32; ++n) {
        for (i = 0; i < 8; ++i) {
            acc += k_long[i];
            acc -= (unsigned long)(i + 1);
        }
    }
    return acc;
}

static unsigned long bench_mul32(void)
{
    unsigned int n;
    unsigned int i;
    unsigned long acc;

    acc = 1;
    for (n = 0; n < REP_MUL32; ++n) {
        for (i = 0; i < 8; ++i) {
            acc = (acc * (k_long[i] | 1UL)) + k_long[i];
        }
    }
    return acc;
}

static unsigned long bench_div32(void)
{
    unsigned int n;
    unsigned int i;
    unsigned long acc;

    acc = 0;
    for (n = 0; n < REP_DIV32; ++n) {
        for (i = 0; i < 8; ++i) {
            acc += k_ldiv_n[i] / k_ldiv_d[i];
            acc += k_ldiv_n[i] % k_ldiv_d[i];
        }
    }
    return acc;
}

static unsigned long bench_fixmul(void)
{
    unsigned int n;
    unsigned int i;
    long acc;

    acc = 0;
    for (n = 0; n < REP_FIX; ++n) {
        for (i = 0; i < 8; ++i) {
            acc += fix_mul(k_fix_a[i], k_fix_b[i]);
        }
    }
    return (unsigned long)acc;
}

static unsigned long bench_poly(void)
{
    unsigned int n;
    unsigned int i;
    long acc;

    acc = 0;
    for (n = 0; n < REP_POLY; ++n) {
        for (i = 0; i < 4; ++i) {
            acc += horner(k_poly_x[i]);
        }
    }
    return (unsigned long)acc;
}

static void store(unsigned char slot, unsigned long value)
{
    results[slot] = value;
}

int main(void)
{
    mark(0);
    mark(1);
    store(0, bench_add16());
    mark(2);
    store(1, bench_logic16());
    mark(3);
    store(2, bench_mul16());
    mark(4);
    store(3, bench_div16());
    mark(5);
    store(4, bench_index());
    mark(6);
    store(5, bench_call());
    mark(7);
    store(6, bench_branch());
    mark(8);
    store(7, bench_mem());
    mark(9);
    store(8, bench_switch());
    mark(10);
    store(9, bench_add32());
    mark(11);
    store(10, bench_mul32());
    mark(12);
    store(11, bench_div32());
    mark(13);
    store(12, bench_fixmul());
    mark(14);
    store(13, bench_poly());
    mark(15);
    return 0;
}
