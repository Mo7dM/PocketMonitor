// Minimal QR Code encoder (ISO/IEC 18004) for the phone address in the Setup
// dialog: byte mode, error correction level M, versions 1-6, so up to 106
// bytes. A PocketMonitor address is at most about 100.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace pmon::qr {

struct Code {
    int size = 0;           // modules per side; 0 = text too long
    std::vector<bool> dark; // row-major, size * size
    bool at(int x, int y) const { return dark[static_cast<size_t>(y) * size + x]; }
};

namespace detail {

// Level M, versions 1-6. All blocks of one version have the same length here.
constexpr int kEccPerBlock[] = {0, 10, 16, 26, 18, 24, 16};
constexpr int kBlocks[] = {0, 1, 1, 1, 2, 2, 4};

inline int rawModules(int ver) { // data + ECC modules, including remainder bits
    int n = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        const int align = ver / 7 + 2;
        n -= (25 * align - 10) * align - 55;
    }
    return n;
}
inline int dataCodewords(int ver) { return rawModules(ver) / 8 - kEccPerBlock[ver] * kBlocks[ver]; }

inline uint8_t gfMul(uint8_t x, uint8_t y) { // GF(256), polynomial 0x11D
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return static_cast<uint8_t>(z);
}

inline std::vector<uint8_t> reedSolomon(const std::vector<uint8_t>& data, int degree) {
    std::vector<uint8_t> gen(degree, 0); // generator polynomial, leading 1 omitted
    gen[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            gen[j] = gfMul(gen[j], root);
            if (j + 1 < degree) gen[j] ^= gen[j + 1];
        }
        root = gfMul(root, 2);
    }
    std::vector<uint8_t> rem(degree, 0);
    for (uint8_t b : data) {
        const uint8_t factor = b ^ rem[0];
        rem.erase(rem.begin());
        rem.push_back(0);
        for (int i = 0; i < degree; ++i) rem[i] ^= gfMul(gen[i], factor);
    }
    return rem;
}

struct Grid {
    int size;
    std::vector<bool> dark, reserved;
    explicit Grid(int s) : size(s), dark(s * s), reserved(s * s) {}
    void set(int x, int y, bool d) { dark[y * size + x] = d; reserved[y * size + x] = true; }
};

inline void drawFinder(Grid& g, int cx, int cy) { // 7x7 finder plus its light separator
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= g.size || y >= g.size) continue;
            const int d = (std::max)(std::abs(dx), std::abs(dy));
            g.set(x, y, d != 2 && d != 4);
        }
}

inline void drawFormat(Grid& g, int mask) {
    const int data = (0 << 3) | mask; // level M has format bits 00
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412;
    auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
    const int s = g.size;
    for (int i = 0; i <= 5; ++i) g.set(8, i, bit(i));
    g.set(8, 7, bit(6));
    g.set(8, 8, bit(7));
    g.set(7, 8, bit(8));
    for (int i = 9; i < 15; ++i) g.set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; ++i) g.set(s - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i) g.set(8, s - 15 + i, bit(i));
    g.set(8, s - 8, true); // the "dark module"
}

inline bool maskBit(int mask, int x, int y) {
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

inline long penalty(const Grid& g) {
    const int s = g.size;
    long score = 0;
    auto dark = [&](int x, int y) { return g.dark[y * s + x]; };
    for (int pass = 0; pass < 2; ++pass) { // rows, then columns
        auto at = [&](int i, int j) { return pass == 0 ? dark(j, i) : dark(i, j); };
        for (int i = 0; i < s; ++i) {
            int run = 1; // N1: runs of 5+ of the same colour
            for (int j = 1; j <= s; ++j) {
                if (j < s && at(i, j) == at(i, j - 1)) { ++run; continue; }
                if (run >= 5) score += 3 + (run - 5);
                run = 1;
            }
            // N3: 1:1:3:1:1 finder-like pattern with 4 light modules on one side
            auto light = [&](int j) { return j < 0 || j >= s || !at(i, j); };
            for (int j = 0; j + 6 < s; ++j) {
                static const bool pat[7] = {true, false, true, true, true, false, true};
                bool match = true;
                for (int k = 0; k < 7 && match; ++k) match = at(i, j + k) == pat[k];
                if (!match) continue;
                const bool before = light(j - 1) && light(j - 2) && light(j - 3) && light(j - 4);
                const bool after = light(j + 7) && light(j + 8) && light(j + 9) && light(j + 10);
                if (before || after) score += 40;
            }
        }
    }
    int darkCount = 0; // N2: 2x2 blocks; N4: balance of dark and light
    for (int y = 0; y < s; ++y)
        for (int x = 0; x < s; ++x) {
            darkCount += dark(x, y);
            if (x + 1 < s && y + 1 < s && dark(x, y) == dark(x + 1, y) && dark(x, y) == dark(x, y + 1) &&
                dark(x, y) == dark(x + 1, y + 1))
                score += 3;
        }
    const int total = s * s;
    score += ((std::abs(darkCount * 20 - total * 10) + total - 1) / total - 1) * 10;
    return score;
}

} // namespace detail

// mask: 0-7 to force one (for tests), -1 = pick the best as the standard says.
inline Code encode(const std::string& text, int mask = -1) {
    using namespace detail;
    int ver = 1;
    while (ver <= 6 && 4 + 8 + 8 * static_cast<int>(text.size()) > dataCodewords(ver) * 8) ++ver;
    if (ver > 6) return {};

    // Data: byte mode, 8-bit length, the bytes, terminator, then pad bytes.
    std::vector<bool> bits;
    auto put = [&bits](int v, int n) { for (int i = n - 1; i >= 0; --i) bits.push_back(((v >> i) & 1) != 0); };
    put(0x4, 4);
    put(static_cast<int>(text.size()), 8);
    for (unsigned char c : text) put(c, 8);
    const int capacity = dataCodewords(ver) * 8;
    put(0, (std::min)(4, capacity - static_cast<int>(bits.size())));
    while (bits.size() % 8) bits.push_back(false);
    for (int pad = 0xEC; static_cast<int>(bits.size()) < capacity; pad ^= 0xEC ^ 0x11) put(pad, 8);
    std::vector<uint8_t> data(bits.size() / 8);
    for (size_t i = 0; i < bits.size(); ++i) data[i / 8] |= static_cast<uint8_t>(bits[i] << (7 - i % 8));

    // Split into blocks, add error correction, interleave.
    const int nBlocks = kBlocks[ver], ecc = kEccPerBlock[ver];
    const int blockLen = static_cast<int>(data.size()) / nBlocks;
    std::vector<std::vector<uint8_t>> blocks, eccs;
    for (int b = 0; b < nBlocks; ++b) {
        blocks.emplace_back(data.begin() + b * blockLen, data.begin() + (b + 1) * blockLen);
        eccs.push_back(reedSolomon(blocks.back(), ecc));
    }
    std::vector<uint8_t> all;
    for (int i = 0; i < blockLen; ++i) for (auto& b : blocks) all.push_back(b[i]);
    for (int i = 0; i < ecc; ++i) for (auto& e : eccs) all.push_back(e[i]);

    // Fixed patterns. Versions 2-6 have exactly one alignment pattern.
    const int s = ver * 4 + 17;
    Grid g(s);
    drawFinder(g, 3, 3);
    drawFinder(g, s - 4, 3);
    drawFinder(g, 3, s - 4);
    for (int i = 0; i < s; ++i) {
        if (!g.reserved[6 * s + i]) g.set(i, 6, i % 2 == 0);
        if (!g.reserved[i * s + 6]) g.set(6, i, i % 2 == 0);
    }
    if (ver >= 2)
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                g.set(s - 7 + dx, s - 7 + dy, (std::max)(std::abs(dx), std::abs(dy)) != 1);
    drawFormat(g, 0); // reserves the format areas; redrawn with the real mask below

    // Codewords in the two-column zigzag, from the bottom-right corner.
    size_t i = 0;
    for (int right = s - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < s; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? s - 1 - vert : vert;
                if (g.reserved[y * s + x]) continue;
                if (i < all.size() * 8) g.dark[y * s + x] = ((all[i >> 3] >> (7 - (i & 7))) & 1) != 0;
                ++i; // remainder bits stay light
            }
    }

    auto applyMask = [&](Grid& m, int k) {
        for (int y = 0; y < s; ++y)
            for (int x = 0; x < s; ++x)
                if (!m.reserved[y * s + x] && maskBit(k, x, y)) m.dark[y * s + x] = !m.dark[y * s + x];
        drawFormat(m, k);
    };
    if (mask < 0) {
        long best = -1;
        for (int k = 0; k < 8; ++k) {
            Grid t = g;
            applyMask(t, k);
            const long p = penalty(t);
            if (best < 0 || p < best) { best = p; mask = k; }
        }
    }
    applyMask(g, mask);
    return {s, g.dark};
}

} // namespace pmon::qr
