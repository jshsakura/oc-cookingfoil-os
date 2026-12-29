/*
 * Ed25519 (RFC 8032), after TweetNaCl by Bernstein and others, which is in the public domain. Small and not quick: some
 * tens of milliseconds a signature on a board, once for every login.
 */
#include "ed25519.h"

#include <string.h>

/* ------------------------------------------------------------------ SHA-512 */

typedef struct {
    uint64_t h[8];
    uint8_t block[128];
    size_t all;
} sha_t;

static const uint64_t K[80] = {
    0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
    0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
    0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
    0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
    0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
    0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
    0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
    0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
    0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
    0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
    0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
    0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
    0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
    0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
    0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
    0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
    0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
    0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
    0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
    0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull,
};
static uint64_t turn(uint64_t x, int by) { return x >> by | x << (64 - by); }
static void sha_block(sha_t *s)
{
    uint64_t w[16], v[8];
    for (int i = 0; i < 16; i++) {
        w[i] = 0;
        for (int b = 0; b < 8; b++) w[i] = w[i] << 8 | s->block[i * 8 + b];
    }
    memcpy(v, s->h, sizeof v);
    for (int i = 0; i < 80; i++) {
        if (i > 15) {
            const uint64_t a = w[(i + 1) & 15], b = w[(i + 14) & 15];
            w[i & 15] += w[(i + 9) & 15] + (turn(a, 1) ^ turn(a, 8) ^ a >> 7) + (turn(b, 19) ^ turn(b, 61) ^ b >> 6);
        }
        const uint64_t t = v[7] + (turn(v[4], 14) ^ turn(v[4], 18) ^ turn(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i & 15];
        const uint64_t u = (turn(v[0], 28) ^ turn(v[0], 34) ^ turn(v[0], 39)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += t, v[0] = t + u;
    }
    for (int i = 0; i < 8; i++) s->h[i] += v[i];
}
static void sha_begin(sha_t *s)
{
    static const uint64_t H[8] = {
    0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
    0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull,
    };
    memcpy(s->h, H, sizeof H);
    s->all = 0;
}
static void sha_add(sha_t *s, const uint8_t *p, size_t n)
{
    while (n--) {
        s->block[s->all++ & 127] = *p++;
        if (!(s->all & 127)) sha_block(s);
    }
}
static void sha_end(sha_t *s, uint8_t out[64])
{
    const uint64_t bits = (uint64_t) s->all * 8;
    sha_add(s, (const uint8_t[]){0x80}, 1);
    while ((s->all & 127) != 120) sha_add(s, (const uint8_t[]){0}, 1);
    for (int i = 7; i >= 0; i--) sha_add(s, (const uint8_t[]){(uint8_t) (bits >> i * 8)}, 1);
    for (int i = 0; i < 64; i++) out[i] = (uint8_t) (s->h[i / 8] >> (56 - i % 8 * 8));
}

/* ------------------------------------------------------------------ the field, sixteen limbs of sixteen bits */

typedef int64_t gf[16];
static const gf ZERO = {0}, ONE = {1};
static const gf D2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
static const gf BASE_X = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
static const gf BASE_Y = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};

static void carry(gf o)
{
    for (int i = 0; i < 16; i++) {
        o[i] += 65536;
        const int64_t c = o[i] >> 16;
        o[(i + 1) % 16] += c - 1 + (i == 15 ? 37 * (c - 1) : 0);
        o[i] -= c * 65536;
    }
}
/* Trades the two when b is 1, in the same time either way. */
static void swap_if(gf p, gf q, int b)
{
    const int64_t c = ~((int64_t) b - 1);
    for (int i = 0; i < 16; i++) {
        const int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t, q[i] ^= t;
    }
}
static void pack(uint8_t *o, const gf n)
{
    gf m, t;
    memcpy(t, n, sizeof t);
    carry(t), carry(t), carry(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xffff - (m[i - 1] >> 16 & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - (m[14] >> 16 & 1);
        const int b = (int) (m[15] >> 16 & 1);
        m[14] &= 0xffff;
        swap_if(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) o[2 * i] = (uint8_t) t[i], o[2 * i + 1] = (uint8_t) (t[i] >> 8);
}
static void plus(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void minus(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void times(gf o, const gf a, const gf b)
{
    int64_t t[31] = {0};
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    memcpy(o, t, sizeof(gf));
    carry(o), carry(o);
}
static void inverse(gf o, const gf i)
{
    gf c;
    memcpy(c, i, sizeof c);
    for (int a = 253; a >= 0; a--) {
        times(c, c, c);
        if (a != 2 && a != 4) times(c, c, i);
    }
    memcpy(o, c, sizeof c);
}

/* ------------------------------------------------------------------ the curve */

static void add(gf p[4], gf q[4])
{
    gf a, b, c, d, t, e, f, g, h;
    minus(a, p[1], p[0]), minus(t, q[1], q[0]), times(a, a, t);
    plus(b, p[0], p[1]), plus(t, q[0], q[1]), times(b, b, t);
    times(c, p[3], q[3]), times(c, c, D2);
    times(d, p[2], q[2]), plus(d, d, d);
    minus(e, b, a), minus(f, d, c), plus(g, d, c), plus(h, b, a);
    times(p[0], e, f), times(p[1], h, g), times(p[2], g, f), times(p[3], e, h);
}
/* So many times the base point, packed. */
static void base_times(uint8_t out[32], const uint8_t *s)
{
    gf p[4], q[4], tx, ty, zi;
    memcpy(p[0], ZERO, sizeof(gf)), memcpy(p[1], ONE, sizeof(gf)), memcpy(p[2], ONE, sizeof(gf)), memcpy(p[3], ZERO, sizeof(gf));
    memcpy(q[0], BASE_X, sizeof(gf)), memcpy(q[1], BASE_Y, sizeof(gf)), memcpy(q[2], ONE, sizeof(gf)), times(q[3], BASE_X, BASE_Y);
    for (int i = 255; i >= 0; i--) {
        const int b = s[i / 8] >> (i & 7) & 1;
        for (int k = 0; k < 4; k++) swap_if(p[k], q[k], b);
        add(q, p), add(p, p);
        for (int k = 0; k < 4; k++) swap_if(p[k], q[k], b);
    }
    inverse(zi, p[2]);
    times(tx, p[0], zi), times(ty, p[1], zi);
    uint8_t x[32];
    pack(out, ty), pack(x, tx);
    out[31] ^= (uint8_t) ((x[0] & 1) << 7);
}

static const int64_t L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14, [31] = 0x10};
static void modulo(uint8_t *r, int64_t x[64])
{
    int64_t c;
    for (int i = 63; i >= 32; i--) {
        c = 0;
        int j;
        for (j = i - 32; j < i - 12; j++) {
            x[j] += c - 16 * x[i] * L[j - (i - 32)];
            c = (x[j] + 128) >> 8;
            x[j] -= c * 256;
        }
        x[j] += c;
        x[i] = 0;
    }
    c = 0;
    for (int j = 0; j < 32; j++) {
        x[j] += c - (x[31] >> 4) * L[j];
        c = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; j++) x[j] -= c * L[j];
    for (int i = 0; i < 32; i++) {
        x[i + 1] += x[i] >> 8;
        r[i] = (uint8_t) x[i];
    }
}
static void reduce(uint8_t out[32], const uint8_t in[64])
{
    int64_t x[64];
    for (int i = 0; i < 64; i++) x[i] = in[i];
    modulo(out, x);
}

static void spread(const uint8_t seed[32], uint8_t d[64])
{
    sha_t s;
    sha_begin(&s), sha_add(&s, seed, 32), sha_end(&s, d);
    d[0] &= 248, d[31] &= 127, d[31] |= 64;
}
void ed25519_public(const uint8_t seed[32], uint8_t out[32])
{
    uint8_t d[64];
    spread(seed, d);
    base_times(out, d);
    memset(d, 0, sizeof d);
}
void ed25519_sign(const uint8_t seed[32], const uint8_t public[32], const uint8_t *text, size_t size, uint8_t out[64])
{
    uint8_t d[64], h[64], r[32], k[32];
    sha_t s;
    spread(seed, d);
    sha_begin(&s), sha_add(&s, d + 32, 32), sha_add(&s, text, size), sha_end(&s, h);
    reduce(r, h);
    base_times(out, r);
    sha_begin(&s), sha_add(&s, out, 32), sha_add(&s, public, 32), sha_add(&s, text, size), sha_end(&s, h);
    reduce(k, h);
    int64_t x[64] = {0};
    for (int i = 0; i < 32; i++) x[i] = r[i];
    for (int i = 0; i < 32; i++) for (int j = 0; j < 32; j++) x[i + j] += (int64_t) k[i] * d[j];
    modulo(out + 32, x);
    memset(d, 0, sizeof d), memset(r, 0, sizeof r);
}
