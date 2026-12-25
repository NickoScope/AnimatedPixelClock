// One QR code: version 2 (25 x 25), error level Q, alphanumeric, up to 29 characters. Enough for
// "HTTP://192.168.100.100/AGENT", and a quarter of it may be lost to glare. ISO/IEC 18004.
#pragma once
#include <stdint.h>
#include <string.h>

namespace orc {
enum { QR_N = 25, QR_TEXT_MAX = 29 };

// m: 1 dark. false: the text does not fit or has a character outside 0-9 A-Z $%*+-./: and space.
inline bool qr_make(const char *text, uint8_t m[QR_N][QR_N]) {
    static const char SET[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";
    enum { DATA = 22, EC = 22, N = QR_N };
    const size_t len = strlen(text);
    if (!len || len > QR_TEXT_MAX) return false;
    uint8_t cw[DATA + EC]; memset(cw, 0, sizeof cw);
    int bit = 0;
    auto put = [&](uint32_t v, int n) { while (n--) { if ((v >> n) & 1) cw[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7)); bit++; } };
    put(2, 4); put((uint32_t)len, 9);
    for (size_t i = 0; i < len; i += 2) {
        const char *a = strchr(SET, text[i]), *b = i + 1 < len ? strchr(SET, text[i + 1]) : SET;
        if (!a || !b) return false;
        if (i + 1 < len) put((uint32_t)((a - SET) * 45 + (b - SET)), 11); else put((uint32_t)(a - SET), 6);
    }
    bit += DATA * 8 - bit < 4 ? DATA * 8 - bit : 4;                 // the terminator is zeros
    for (int i = (bit + 7) / 8, k = 0; i < DATA; i++, k ^= 1) cw[i] = k ? 0x11 : 0xEC;

    // Reed-Solomon over GF(256), 0x11D
    uint8_t ex[512], lg[256] = {0}, gen[EC + 1] = {1};
    for (int i = 0, x = 1; i < 255; i++) { ex[i] = ex[i + 255] = (uint8_t)x; lg[x] = (uint8_t)i; x <<= 1; if (x & 256) x ^= 0x11D; }
    for (int i = 0; i < EC; i++)                                    // gen[0] is the leading 1
        for (int j = i + 1; j > 0; j--) gen[j] ^= gen[j - 1] ? ex[lg[gen[j - 1]] + i] : 0;
    uint8_t r[DATA + EC]; memcpy(r, cw, DATA); memset(r + DATA, 0, EC);
    for (int i = 0; i < DATA; i++) if (r[i]) { const int f = lg[r[i]]; for (int j = 1; j <= EC; j++) if (gen[j]) r[i + j] ^= ex[f + lg[gen[j]]]; }
    memcpy(cw + DATA, r + DATA, EC);

    enum : uint8_t { FREE = 2 };
    memset(m, FREE, N * N);
    auto finder = [&](int y, int x) {
        for (int i = -1; i <= 7; i++) for (int j = -1; j <= 7; j++) {
            if (y + i < 0 || y + i >= N || x + j < 0 || x + j >= N) continue;
            const bool ring = i >= 0 && i <= 6 && j >= 0 && j <= 6 && (i == 0 || i == 6 || j == 0 || j == 6);
            m[y + i][x + j] = ring || (i >= 2 && i <= 4 && j >= 2 && j <= 4);
        }
    };
    finder(0, 0); finder(0, N - 7); finder(N - 7, 0);
    for (int i = 8; i < N - 8; i++) m[6][i] = m[i][6] = !(i & 1);
    for (int i = -2; i <= 2; i++) for (int j = -2; j <= 2; j++) m[18 + i][18 + j] = i == -2 || i == 2 || j == -2 || j == 2 || (!i && !j);
    // the format: level Q, mask 0, with its BCH code; twice, and the dark module
    const uint32_t d = 3u << 3; uint32_t rem = d;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const uint32_t f = (d << 10 | rem) ^ 0x5412;
    auto fb = [&](int i) { return (uint8_t)((f >> i) & 1); };
    for (int i = 0; i <= 5; i++) m[i][8] = fb(i);
    m[7][8] = fb(6); m[8][8] = fb(7); m[8][7] = fb(8);
    for (int i = 9; i < 15; i++) m[8][14 - i] = fb(i);
    for (int i = 0; i < 8; i++) m[8][N - 1 - i] = fb(i);
    for (int i = 8; i < 15; i++) m[N - 15 + i][8] = fb(i);
    m[N - 8][8] = 1;
    int at = 0;
    for (int right = N - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int v = 0; v < N; v++) for (int j = 0; j < 2; j++) {
            const int x = right - j, y = ((right + 1) & 2) == 0 ? N - 1 - v : v;
            if (m[y][x] != FREE) continue;
            const uint8_t b = at < (DATA + EC) * 8 ? (cw[at >> 3] >> (7 - (at & 7))) & 1 : 0; at++;
            m[y][x] = b ^ (uint8_t)(((x + y) & 1) == 0);
        }
    }
    return true;
}
}  // namespace orc
