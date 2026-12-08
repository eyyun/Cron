// Cron - Canlı TTPF (RDS5 / ETPF) Vitrin Görseli Okuyucu (MIT Lisansı).
// Oyunun kendi data\ttdb\ui\ttdb_ui.ttpf dosyasından araçların 512x256 BC7/BC1 stüdyo
// showroom görsellerini çalışma zamanında doğrudan okuyup çözer. Harici araç veya
// gömülü oyun görseli gerektirmez.
#include "kerosene.h"

#include <cstring>
#include <unordered_map>

namespace ttpf {
namespace {

// ---- küçük yardımcılar ----
inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
inline uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint64_t rd64(const uint8_t* p) { return uint64_t(rd32(p)) | (uint64_t(rd32(p + 4)) << 32); }
inline uint64_t alignUp(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }

// ============================================================================================
//  RFC-1950 / RFC-1951 (zlib / DEFLATE) saf C++ çözücü
// ============================================================================================
struct BitStream {
    const uint8_t* p = nullptr;
    size_t len = 0, pos = 0;
    uint64_t buf = 0;
    int bits = 0;

    void fill(int need) {
        while (bits < need && pos < len) {
            buf |= uint64_t(p[pos++]) << bits;
            bits += 8;
        }
    }
    uint32_t take(int n) {
        if (n == 0) return 0;
        fill(n);
        uint32_t v = uint32_t(buf & ((uint64_t(1) << n) - 1));
        buf >>= n;
        bits -= n;
        return v;
    }
    void alignByte() {
        int drop = bits & 7;
        buf >>= drop;
        bits -= drop;
    }
    bool readRawByte(uint8_t* out) {
        if (bits >= 8) {
            *out = uint8_t(buf & 0xFF);
            buf >>= 8;
            bits -= 8;
            return true;
        }
        if (pos >= len) return false;
        *out = p[pos++];
        return true;
    }
};

struct Huff {
    static constexpr int kMaxBits = 15;
    int count[kMaxBits + 1] = {};
    uint16_t sym[320] = {};

    bool build(const uint8_t* lengths, int n) {
        memset(count, 0, sizeof(count));
        for (int i = 0; i < n; ++i) {
            if (lengths[i] > kMaxBits) return false;
            count[lengths[i]]++;
        }
        if (count[0] == n) return true;
        int offs[kMaxBits + 1] = {};
        int sum = 0;
        for (int b = 1; b <= kMaxBits; ++b) {
            offs[b] = sum;
            sum += count[b];
        }
        if (sum > 320) return false;
        for (int i = 0; i < n; ++i) {
            if (lengths[i] > 0) sym[offs[lengths[i]]++] = uint16_t(i);
        }
        return true;
    }

    int decode(BitStream& bs) const {
        int code = 0, first = 0, idx = 0;
        for (int b = 1; b <= kMaxBits; ++b) {
            bs.fill(1);
            if (bs.bits < 1) return -1;
            code |= int(bs.buf & 1);
            bs.buf >>= 1;
            bs.bits -= 1;
            int cnt = count[b];
            if (code - cnt < first) return sym[idx + (code - first)];
            idx += cnt;
            first = (first + cnt) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool inflateZlib(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& dst, size_t maxOut) {
    if (srcLen < 6) return false;
    uint8_t cmf = src[0], flg = src[1];
    if ((cmf & 0x0F) != 8) return false;
    if (((uint32_t(cmf) << 8) | flg) % 31 != 0) return false;
    size_t off = 2;
    if (flg & 0x20) {
        if (srcLen < 10) return false;
        off += 4;
    }

    BitStream bs{src + off, srcLen - off, 0, 0, 0};
    dst.clear();

    static const uint16_t kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const uint8_t kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const uint16_t kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const uint8_t kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };
    static const uint8_t kClOrder[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };

    bool finalBlock = false;
    while (!finalBlock) {
        finalBlock = bs.take(1) != 0;
        uint32_t btype = bs.take(2);
        if (btype == 0) {
            bs.alignByte();
            uint8_t h[4];
            for (int i = 0; i < 4; ++i)
                if (!bs.readRawByte(&h[i])) return false;
            uint16_t len = rd16(h), nlen = rd16(h + 2);
            if ((len ^ 0xFFFFu) != nlen) return false;
            if (dst.size() + len > maxOut) return false;
            for (uint16_t i = 0; i < len; ++i) {
                uint8_t b;
                if (!bs.readRawByte(&b)) return false;
                dst.push_back(b);
            }
        } else if (btype == 1 || btype == 2) {
            Huff litHuff, distHuff;
            if (btype == 1) {
                uint8_t ll[288], dl[32];
                for (int i = 0; i < 144; ++i) ll[i] = 8;
                for (int i = 144; i < 256; ++i) ll[i] = 9;
                for (int i = 256; i < 280; ++i) ll[i] = 7;
                for (int i = 280; i < 288; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dl[i] = 5;
                litHuff.build(ll, 288);
                distHuff.build(dl, 32);
            } else {
                int hlit = int(bs.take(5)) + 257;
                int hdist = int(bs.take(5)) + 1;
                int hclen = int(bs.take(4)) + 4;
                if (hlit > 286 || hdist > 30) return false;
                uint8_t clLen[19] = {};
                for (int i = 0; i < hclen; ++i) clLen[kClOrder[i]] = uint8_t(bs.take(3));
                Huff clHuff;
                if (!clHuff.build(clLen, 19)) return false;

                uint8_t lens[320] = {};
                int i = 0, total = hlit + hdist;
                while (i < total) {
                    int s = clHuff.decode(bs);
                    if (s < 0) return false;
                    if (s < 16) {
                        lens[i++] = uint8_t(s);
                    } else if (s == 16) {
                        if (i == 0) return false;
                        int rep = int(bs.take(2)) + 3;
                        uint8_t v = lens[i - 1];
                        if (i + rep > total) return false;
                        while (rep--) lens[i++] = v;
                    } else if (s == 17) {
                        int rep = int(bs.take(3)) + 3;
                        if (i + rep > total) return false;
                        while (rep--) lens[i++] = 0;
                    } else if (s == 18) {
                        int rep = int(bs.take(7)) + 11;
                        if (i + rep > total) return false;
                        while (rep--) lens[i++] = 0;
                    } else {
                        return false;
                    }
                }
                if (!litHuff.build(lens, hlit) || !distHuff.build(lens + hlit, hdist)) return false;
            }

            for (;;) {
                int sym = litHuff.decode(bs);
                if (sym < 0) return false;
                if (sym < 256) {
                    if (dst.size() >= maxOut) return false;
                    dst.push_back(uint8_t(sym));
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li < 0 || li >= 29) return false;
                    size_t length = kLenBase[li] + bs.take(kLenExtra[li]);
                    int di = distHuff.decode(bs);
                    if (di < 0 || di >= 30) return false;
                    size_t dist = kDistBase[di] + bs.take(kDistExtra[di]);
                    if (dist == 0 || dist > dst.size() || dst.size() + length > maxOut) return false;
                    for (size_t k = 0; k < length; ++k) dst.push_back(dst[dst.size() - dist]);
                }
            }
        } else {
            return false;
        }
    }
    return true;
}

// ============================================================================================
//  AMD Gfx10 (RDNA2 / Xbox Series) SW_64KB_D & SW_4KB_S detile
// ============================================================================================
bool detileBlocks(int width, int height, int eb, int mode, const uint8_t* tiled, size_t tiledLen,
                  std::vector<uint8_t>& out) {
    const int blocksW = (width + 3) / 4;
    const int blocksH = (height + 3) / 4;
    const int tileMode = (mode >> 1) & 0xF;
    const int tile = (tileMode == 0) ? 65536 : 4096;

    // Mesa addrlib GFX10_SW_64K_D_RBPLUS & GFX10_SW_4K_S_RBPLUS (eb = 8 veya 16)
    static const int8_t kPat64_16[16] = {0, 0, 0, 0, 1, -1, 2, -2, -3, 3, -4, 4, -5, 5, -6, 6};
    static const int8_t kPat64_8[16]  = {0, 0, 0, 1, -1, 2, 3, -2, -3, 4, -4, 5, -5, 6, -6, 7};
    static const int8_t kPat4_16[12]  = {0, 0, 0, 0, -1, -2, 1, 2, -3, 3, -4, 4};
    static const int8_t kPat4_8[12]   = {0, 0, 0, 1, -1, -2, 2, 3, -3, 4, -4, 5};

    const int8_t* pat = nullptr;
    int patLen = 0, bw = 0, bh = 0;
    if (tile == 65536 && eb == 16) { pat = kPat64_16; patLen = 16; bw = 64; bh = 64; }
    else if (tile == 65536 && eb == 8) { pat = kPat64_8; patLen = 16; bw = 128; bh = 64; }
    else if (tile == 4096 && eb == 16) { pat = kPat4_16; patLen = 12; bw = 16; bh = 16; }
    else if (tile == 4096 && eb == 8) { pat = kPat4_8; patLen = 12; bw = 32; bh = 16; }
    else return false;

    const int paddedW = ((blocksW + bw - 1) / bw) * bw;
    const int paddedH = ((blocksH + bh - 1) / bh) * bh;
    const int tilesX = paddedW / bw;
    const size_t need = size_t(tilesX) * size_t(paddedH / bh) * size_t(tile);
    if (tiledLen < need) return false;

    out.resize(size_t(blocksW) * size_t(blocksH) * size_t(eb));
    const size_t rowStride = size_t(tilesX) * size_t(tile);

    std::vector<size_t> xOff(size_t(blocksW), 0);
    for (int x = 0; x < blocksW; ++x) {
        size_t o = size_t(x / bw) * size_t(tile);
        for (int bit = 0; bit < patLen; ++bit) {
            int s = pat[bit];
            if (s > 0 && ((x >> (s - 1)) & 1)) o |= size_t(1) << bit;
        }
        xOff[size_t(x)] = o;
    }

    for (int y = 0; y < blocksH; ++y) {
        size_t yBase = size_t(y / bh) * rowStride;
        for (int bit = 0; bit < patLen; ++bit) {
            int s = pat[bit];
            if (s < 0 && ((y >> (-s - 1)) & 1)) yBase |= size_t(1) << bit;
        }
        uint8_t* dstRow = out.data() + size_t(y) * size_t(blocksW) * size_t(eb);
        for (int x = 0; x < blocksW; ++x) {
            memcpy(dstRow + size_t(x) * size_t(eb), tiled + yBase + xOff[size_t(x)], size_t(eb));
        }
    }
    return true;
}

// ============================================================================================
//  Khronos BPTC (BC7) + BC1 + BC3 blok çözücüler -> 32-bit BGRA
// ============================================================================================
struct Bc7Mode { uint8_t ns, pb, rb, isb, cb, ab, epb, spb, ib, ib2; };
static const Bc7Mode kBc7Modes[8] = {
    {3, 4, 0, 0, 4, 0, 1, 0, 3, 0},
    {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
    {3, 6, 0, 0, 5, 0, 0, 0, 2, 0},
    {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
    {1, 0, 2, 1, 5, 6, 0, 0, 2, 3},
    {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
    {1, 0, 0, 0, 7, 7, 1, 0, 4, 0},
    {2, 6, 0, 0, 5, 5, 1, 0, 2, 0},
};
static const uint16_t kPart2[64] = {
    0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80,
    0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000,
    0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310, 0x3100, 0x8cce,
    0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c,
    0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a,
    0x73ce, 0x13c8, 0x324c, 0x3bdc, 0x6996, 0xc33c, 0x9966, 0x0660,
    0x0272, 0x04e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c,
    0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0x0fcc, 0x7744, 0xee22,
};
static const uint32_t kPart3[64] = {
    0xaa685050u, 0x6a5a5040u, 0x5a5a4200u, 0x5450a0a8u, 0xa5a50000u, 0xa0a05050u, 0x5555a0a0u, 0x5a5a5050u,
    0xaa550000u, 0xaa555500u, 0xaaaa5500u, 0x90909090u, 0x94949494u, 0xa4a4a4a4u, 0xa9a59450u, 0x2a0a4250u,
    0xa5945040u, 0x0a425054u, 0xa5a5a500u, 0x55a0a0a0u, 0xa8a85454u, 0x6a6a4040u, 0xa4a45000u, 0x1a1a0500u,
    0x0050a4a4u, 0xaaa59090u, 0x14696914u, 0x69691400u, 0xa08585a0u, 0xaa821414u, 0x50a4a450u, 0x6a5a0200u,
    0xa9a58000u, 0x5090a0a8u, 0xa8a09050u, 0x24242424u, 0x00aa5500u, 0x24924924u, 0x24499224u, 0x50a50a50u,
    0x500aa550u, 0xaaaa4444u, 0x66660000u, 0xa5a0a5a0u, 0x50a050a0u, 0x69286928u, 0x44aaaa44u, 0x66666600u,
    0xaa444444u, 0x54a854a8u, 0x95809580u, 0x96969600u, 0xa85454a8u, 0x80959580u, 0xaa141414u, 0x96960000u,
    0xaaaa1414u, 0xa05050a0u, 0xa0a5a5a0u, 0x96000000u, 0x40804080u, 0xa9a8a9a8u, 0xaaaaaa44u, 0x2a4a5254u,
};
static const uint8_t kAnchor2[64] = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15,
    15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2,
    15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6,
    6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15,
};
static const uint8_t kAnchor3a[64] = {
    3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3,
    3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15,
    8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15,
    3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3,
};
static const uint8_t kAnchor3b[64] = {
    15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8,
    15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15, 15, 10, 8,
    15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8,
    15, 3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3, 15, 15, 8,
};
static const uint8_t kW2[4]  = {0, 21, 43, 64};
static const uint8_t kW3[8]  = {0, 9, 18, 27, 37, 46, 55, 64};
static const uint8_t kW4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

struct Bits128 {
    uint64_t lo, hi;
    int pos = 0;
    uint32_t read(int n) {
        if (n == 0) return 0;
        uint32_t v = 0;
        if (pos < 64) {
            v = uint32_t(lo >> pos);
            if (pos + n > 64) v |= uint32_t(hi << (64 - pos));
        } else {
            v = uint32_t(hi >> (pos - 64));
        }
        pos += n;
        return v & ((1u << n) - 1u);
    }
};

void decodeBc7Block(const uint8_t* src, uint8_t outBGRA[16][4]) {
    uint8_t b0 = src[0];
    if (b0 == 0) {
        for (int i = 0; i < 16; ++i) { outBGRA[i][0] = outBGRA[i][1] = outBGRA[i][2] = 0; outBGRA[i][3] = 255; }
        return;
    }
    int mode = 0;
    while (mode < 8 && !((b0 >> mode) & 1)) ++mode;
    const Bc7Mode& m = kBc7Modes[mode];

    Bits128 br{rd64(src), rd64(src + 8), mode + 1};
    const int part = int(br.read(m.pb));
    const int rot  = int(br.read(m.rb));
    const int isel = int(br.read(m.isb));
    const int nEp  = 2 * m.ns;

    int rawC[4][6] = {};
    for (int ch = 0; ch < 3; ++ch)
        for (int k = 0; k < nEp; ++k) rawC[ch][k] = int(br.read(m.cb));
    if (m.ab)
        for (int k = 0; k < nEp; ++k) rawC[3][k] = int(br.read(m.ab));

    int pbits[6] = {};
    bool hasP = false;
    int cBits = m.cb, aBits = m.ab;
    if (m.epb) {
        hasP = true;
        for (int k = 0; k < nEp; ++k) pbits[k] = int(br.read(1));
        cBits += 1;
        if (m.ab) aBits += 1;
    } else if (m.spb) {
        hasP = true;
        int sp[3] = {};
        for (int s = 0; s < m.ns; ++s) sp[s] = int(br.read(1));
        for (int k = 0; k < nEp; ++k) pbits[k] = sp[k >> 1];
        cBits += 1;
    }

    int ep[4][6];
    const int cSh = 8 - cBits, cRep = 2 * cBits - 8;
    for (int ch = 0; ch < 3; ++ch) {
        for (int k = 0; k < nEp; ++k) {
            int v = hasP ? ((rawC[ch][k] << 1) | pbits[k]) : rawC[ch][k];
            ep[ch][k] = (v << cSh) | (v >> cRep);
        }
    }
    if (m.ab) {
        const int aSh = 8 - aBits, aRep = 2 * aBits - 8;
        for (int k = 0; k < nEp; ++k) {
            int v = (hasP && m.epb) ? ((rawC[3][k] << 1) | pbits[k]) : rawC[3][k];
            ep[3][k] = (v << aSh) | (v >> aRep);
        }
    } else {
        for (int k = 0; k < nEp; ++k) ep[3][k] = 255;
    }

    uint8_t subOf[16] = {};
    uint8_t anc[3] = {0, 255, 255};
    if (m.ns == 2) {
        uint16_t mask = kPart2[part];
        for (int p = 0; p < 16; ++p) subOf[p] = uint8_t((mask >> p) & 1);
        anc[1] = kAnchor2[part];
    } else if (m.ns == 3) {
        uint32_t mask = kPart3[part];
        for (int p = 0; p < 16; ++p) subOf[p] = uint8_t((mask >> (2 * p)) & 3);
        anc[1] = kAnchor3a[part];
        anc[2] = kAnchor3b[part];
    }

    int idx1[16], idx2[16];
    for (int p = 0; p < 16; ++p) {
        int nb = (p == anc[subOf[p]]) ? (m.ib - 1) : m.ib;
        idx1[p] = int(br.read(nb));
    }
    if (m.ib2) {
        for (int p = 0; p < 16; ++p) {
            int nb = (p == 0) ? (m.ib2 - 1) : m.ib2;
            idx2[p] = int(br.read(nb));
        }
    }

    auto wtTab = [](int b) -> const uint8_t* { return b == 2 ? kW2 : b == 3 ? kW3 : kW4; };
    const int* cIdx = (m.ib2 && isel) ? idx2 : idx1;
    const int* aIdx = (m.ib2 && !isel) ? idx2 : idx1;
    const uint8_t* cWt = wtTab((m.ib2 && isel) ? m.ib2 : m.ib);
    const uint8_t* aWt = wtTab((m.ib2 && !isel) ? m.ib2 : m.ib);

    for (int p = 0; p < 16; ++p) {
        int s2 = int(subOf[p]) * 2;
        int wc = cWt[cIdx[p]], iwc = 64 - wc;
        int wa = aWt[aIdx[p]], iwa = 64 - wa;
        int r = (iwc * ep[0][s2] + wc * ep[0][s2 + 1] + 32) >> 6;
        int g = (iwc * ep[1][s2] + wc * ep[1][s2 + 1] + 32) >> 6;
        int b = (iwc * ep[2][s2] + wc * ep[2][s2 + 1] + 32) >> 6;
        int a = (iwa * ep[3][s2] + wa * ep[3][s2 + 1] + 32) >> 6;
        if (rot == 1) std::swap(r, a);
        else if (rot == 2) std::swap(g, a);
        else if (rot == 3) std::swap(b, a);
        outBGRA[p][0] = uint8_t(b);
        outBGRA[p][1] = uint8_t(g);
        outBGRA[p][2] = uint8_t(r);
        outBGRA[p][3] = uint8_t(a);
    }
}

void decodeBc1Block(const uint8_t* src, uint8_t outBGRA[16][4], bool forceFourColor = false) {
    uint16_t c0 = rd16(src), c1 = rd16(src + 2);
    uint32_t bits = rd32(src + 4);
    uint8_t pal[4][4];
    auto unpack565 = [](uint16_t c, uint8_t p[4]) {
        int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
        p[2] = uint8_t((r << 3) | (r >> 2));
        p[1] = uint8_t((g << 2) | (g >> 4));
        p[0] = uint8_t((b << 3) | (b >> 2));
        p[3] = 255;
    };
    unpack565(c0, pal[0]);
    unpack565(c1, pal[1]);
    if (forceFourColor || c0 > c1) {
        for (int i = 0; i < 3; ++i) {
            pal[2][i] = uint8_t((2 * pal[0][i] + pal[1][i] + 1) / 3);
            pal[3][i] = uint8_t((pal[0][i] + 2 * pal[1][i] + 1) / 3);
        }
        pal[2][3] = pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; ++i) {
            pal[2][i] = uint8_t((pal[0][i] + pal[1][i]) / 2);
            pal[3][i] = 0;
        }
        pal[2][3] = 255;
        pal[3][3] = 0;
    }
    for (int p = 0; p < 16; ++p) {
        int idx = int((bits >> (2 * p)) & 3);
        memcpy(outBGRA[p], pal[idx], 4);
    }
}

void decodeBc3Block(const uint8_t* src, uint8_t outBGRA[16][4]) {
    decodeBc1Block(src + 8, outBGRA, true);
    uint8_t a0 = src[0], a1 = src[1];
    uint8_t ap[8];
    ap[0] = a0; ap[1] = a1;
    if (a0 > a1) {
        for (int i = 1; i <= 6; ++i) ap[i + 1] = uint8_t(((7 - i) * a0 + i * a1 + 3) / 7);
    } else {
        for (int i = 1; i <= 4; ++i) ap[i + 1] = uint8_t(((5 - i) * a0 + i * a1 + 2) / 5);
        ap[6] = 0; ap[7] = 255;
    }
    uint64_t abits = uint64_t(src[2]) | (uint64_t(src[3]) << 8) | (uint64_t(src[4]) << 16) |
                     (uint64_t(src[5]) << 24) | (uint64_t(src[6]) << 32) | (uint64_t(src[7]) << 40);
    for (int p = 0; p < 16; ++p) outBGRA[p][3] = ap[(abits >> (3 * p)) & 7];
}

// ============================================================================================
//  RDS5 / ETPF indeks ve canlı önbellek
// ============================================================================================
struct Chunk {
    uint64_t virt, size, src, packed;
    uint8_t codec;
};

struct Entry {
    uint16_t width, height;
    uint8_t format, mode, mips;
    uint64_t base;
};

bool g_initTried = false;
bool g_ready = false;
std::wstring g_poolPath;
std::wstring g_cacheDir;
std::vector<Chunk> g_chunks;
std::unordered_map<uint64_t, Entry> g_entries;
std::unordered_map<uint64_t, Result> g_texCache;

std::wstring parentDir(const std::wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"" : p.substr(0, s);
}

std::wstring readFirstLine(const std::wstring& path) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return L"";
    char buf[1024] = {};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    std::string s(buf, n);
    if (s.size() >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) s.erase(0, 3);
    size_t nl = s.find_first_of("\r\n");
    if (nl != std::string::npos) s.resize(nl);
    return util::toWide(util::trim(s));
}

std::wstring findPoolPath() {
    auto tryRoot = [](const std::wstring& root) -> std::wstring {
        if (root.empty()) return L"";
        std::wstring p = root + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
        return util::fileExists(p) ? p : L"";
    };

    // 1. Komut satırındaki game_scarlett_master.exe yolu (larp, VIctory, darner hepsi bunu geçer)
    const wchar_t* cmd = GetCommandLineW();
    if (cmd) {
        std::wstring cs(cmd);
        size_t i = 0;
        while (i < cs.size()) {
            while (i < cs.size() && (cs[i] == L' ' || cs[i] == L'\t')) ++i;
            if (i >= cs.size()) break;
            std::wstring tok;
            if (cs[i] == L'"') {
                ++i;
                size_t end = cs.find(L'"', i);
                tok = end == std::wstring::npos ? cs.substr(i) : cs.substr(i, end - i);
                i = end == std::wstring::npos ? cs.size() : end + 1;
            } else {
                size_t end = cs.find_first_of(L" \t", i);
                tok = end == std::wstring::npos ? cs.substr(i) : cs.substr(i, end - i);
                i = end == std::wstring::npos ? cs.size() : end;
            }
            if (tok.size() > 8 && tok.find(L':') != std::wstring::npos) {
                std::wstring d = parentDir(tok);
                if (auto hit = tryRoot(d); !hit.empty()) return hit;
                if (auto hit = tryRoot(parentDir(d)); !hit.empty()) return hit;
            }
        }
    }

    // 2. Çalışma dizini, exe dizini ve mods\ üst klasöründeki game-dir.txt
    wchar_t buf[MAX_PATH] = {};
    std::vector<std::wstring> roots;
    if (GetCurrentDirectoryW(MAX_PATH, buf)) roots.push_back(buf);
    if (GetModuleFileNameW(nullptr, buf, MAX_PATH)) {
        std::wstring ed = parentDir(buf);
        roots.push_back(ed);
        roots.push_back(parentDir(ed));
    }
    std::wstring md = util::moduleDir();
    if (!md.empty() && (md.back() == L'\\' || md.back() == L'/')) md.pop_back();
    roots.push_back(parentDir(md));

    for (const auto& r : roots) {
        if (auto hit = tryRoot(r); !hit.empty()) return hit;
        std::wstring gd = readFirstLine(r + L"\\game-dir.txt");
        if (auto hit = tryRoot(gd); !hit.empty()) return hit;
    }
    return L"";
}

bool initPool() {
    if (g_initTried) return g_ready;
    g_initTried = true;

    g_poolPath = findPoolPath();
    if (g_poolPath.empty()) {
        util::log("ttpf: ttdb_ui.ttpf bulunamadi (vitrin gorselleri kapali)");
        return false;
    }

    FILE* f = _wfopen(g_poolPath.c_str(), L"rb");
    if (!f) return false;
    _fseeki64(f, 0, SEEK_END);
    uint64_t fileSize = uint64_t(_ftelli64(f));
    _fseeki64(f, 0, SEEK_SET);

    uint8_t hdr[24];
    if (fileSize < 256 || fread(hdr, 1, 24, f) != 24 || memcmp(hdr, "RDS5", 4) != 0) {
        fclose(f);
        return false;
    }
    uint32_t count = rd32(hdr + 4);
    if (count < 3 || count > 1000002) { fclose(f); return false; }
    uint32_t chunkCount = count - 2;
    size_t tableBytes = size_t(count - 1) * 8;
    std::vector<uint8_t> table(tableBytes);
    if (fread(table.data(), 1, tableBytes, f) != tableBytes) { fclose(f); return false; }

    g_chunks.reserve(chunkCount);
    for (uint32_t i = 0; i < chunkCount; ++i) {
        uint64_t v = rd64(table.data() + size_t(i) * 8);
        uint64_t nxt = rd64(table.data() + size_t(i + 1) * 8);
        uint64_t start = (v & 0x3FFFFFFull) * 256ull;
        uint64_t end   = (nxt & 0x3FFFFFFull) * 256ull;
        uint64_t virt  = ((v >> 30) & 0x3FFFFFull) * 4096ull;
        uint64_t vend  = ((nxt >> 30) & 0x3FFFFFull) * 4096ull;
        uint64_t pad   = v >> 52;
        uint8_t codec  = uint8_t((v >> 26) & 15);
        if (end <= start + pad || vend <= virt || end > fileSize) { fclose(f); return false; }
        g_chunks.push_back(Chunk{virt, vend - virt, start, end - start - pad, codec});
    }

    uint64_t etpf = alignUp(24ull + tableBytes, 256ull);
    _fseeki64(f, int64_t(etpf), SEEK_SET);
    uint8_t eh[16];
    if (fread(eh, 1, 16, f) != 16 || memcmp(eh, "ETPF", 4) != 0 || rd32(eh + 4) != 634) {
        fclose(f);
        return false;
    }
    uint32_t textures = rd32(eh + 8);
    uint32_t area = rd32(eh + 12);
    if (textures == 0 || textures > 250000 || area < textures * 16) { fclose(f); return false; }

    std::vector<uint8_t> records(area);
    std::vector<uint8_t> ids(size_t(textures) * 32);
    if (fread(records.data(), 1, area, f) != area || fread(ids.data(), 1, ids.size(), f) != ids.size()) {
        fclose(f);
        return false;
    }
    fclose(f);

    g_entries.reserve(textures);
    for (uint32_t i = 0; i < textures; ++i) {
        const uint8_t* r = records.data() + size_t(i) * 16;
        uint32_t a = rd32(r), b = rd32(r + 4), c = rd32(r + 8);
        uint16_t width  = uint16_t((a & 0x3FFF) + 1);
        uint16_t height = uint16_t(((a >> 14) & 0x3FFF) + 1);
        uint8_t nonTail = uint8_t(b & 7);
        uint8_t packedMips = uint8_t(a >> 28);
        uint8_t fmt  = uint8_t((b >> 3) & 0x7F);
        uint8_t dim  = uint8_t((b >> 21) & 3);
        uint8_t mode = uint8_t(b >> 23);
        uint64_t base = uint64_t(c & 0x1FFFFFu) * 4096ull;
        if (dim != 1 || base == 0 || (c & 0x1FFFFFu) == 0x1FFFFFu) continue;

        size_t keyAt = size_t(textures) * 16 + size_t(i) * 8;
        uint64_t assetKey = 0;
        if (keyAt + 8 <= records.size()) assetKey = rd64(records.data() + keyAt);
        else if (keyAt >= records.size() && keyAt - records.size() + 8 <= ids.size())
            assetKey = rd64(ids.data() + (keyAt - records.size()));
        if (!assetKey) continue;

        g_entries[assetKey] = Entry{width, height, fmt, mode, uint8_t(packedMips + nonTail), base};
    }

    wchar_t tmp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, tmp)) {
        g_cacheDir = std::wstring(tmp) + L"CronShowroom\\";
        CreateDirectoryW(g_cacheDir.c_str(), nullptr);
    }

    g_ready = !g_entries.empty();
    util::log("ttpf: ttdb_ui.ttpf yuklendi (%zu gorsel indekslendi)", g_entries.size());
    return g_ready;
}

bool writeBmp32(const std::wstring& path, int w, int h, const std::vector<uint8_t>& bgra) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    uint32_t pixBytes = uint32_t(w * h * 4);
    uint8_t hdr[54] = {};
    hdr[0] = 'B'; hdr[1] = 'M';
    uint32_t fileSz = 54 + pixBytes;
    memcpy(hdr + 2, &fileSz, 4);
    uint32_t off = 54;
    memcpy(hdr + 10, &off, 4);
    uint32_t dib = 40;
    memcpy(hdr + 14, &dib, 4);
    int32_t bw = w, bh = -h;  // negatif yukseklik: yukaridan asagi (top-down)
    memcpy(hdr + 18, &bw, 4);
    memcpy(hdr + 22, &bh, 4);
    uint16_t planes = 1, bpp = 32;
    memcpy(hdr + 26, &planes, 2);
    memcpy(hdr + 28, &bpp, 2);
    memcpy(hdr + 34, &pixBytes, 4);
    bool ok = fwrite(hdr, 1, 54, f) == 54 && fwrite(bgra.data(), 1, pixBytes, f) == pixBytes;
    fclose(f);
    return ok;
}

Result decodeEntry(uint64_t uiKey, const Entry& e) {
    Result r{};
    r.width = e.width;
    r.height = e.height;
    r.dxgi = e.format;

    int eb = 0;
    if (e.format == 98 || e.format == 99 || e.format == 77 || e.format == 78) eb = 16;
    else if (e.format == 71 || e.format == 72) eb = 8;
    else { r.status = Status::Unsupported; return r; }

    if (e.mips != 1 || (e.mode != 0 && e.mode != 2)) { r.status = Status::Unsupported; return r; }

    const int blocksW = (e.width + 3) / 4;
    const int blocksH = (e.height + 3) / 4;
    const int tileMode = (e.mode >> 1) & 0xF;
    const int tile = (tileMode == 0) ? 65536 : 4096;
    const int bw = (tile == 65536) ? (eb == 16 ? 64 : 128) : (eb == 16 ? 16 : 32);
    const int bh = (tile == 65536) ? 64 : 16;
    const size_t allocSize = size_t((blocksW + bw - 1) / bw) * size_t((blocksH + bh - 1) / bh) * size_t(tile);
    if (allocSize == 0 || allocSize > 4 * 1024 * 1024) { r.status = Status::Unsupported; return r; }

    // Sanal aralıktaki chunk'ları bul
    const uint64_t start = e.base, end = start + allocSize;
    auto it = std::upper_bound(g_chunks.begin(), g_chunks.end(), start,
                               [](uint64_t v, const Chunk& c) { return v < c.virt; });
    if (it != g_chunks.begin()) --it;

    std::vector<uint8_t> tiled(allocSize, 0);
    FILE* f = _wfopen(g_poolPath.c_str(), L"rb");
    if (!f) { r.status = Status::Error; return r; }

    uint64_t covered = start;
    std::vector<uint8_t> comp, dec;
    for (; it != g_chunks.end() && it->virt < end; ++it) {
        if (it->virt > covered) { fclose(f); r.status = Status::Error; return r; }
        if (it->codec != 0 && it->codec != 8) {
            fclose(f);
            r.status = Status::Bcpack;
            return r;
        }
        comp.resize(size_t(it->packed));
        _fseeki64(f, int64_t(it->src), SEEK_SET);
        if (fread(comp.data(), 1, comp.size(), f) != comp.size()) { fclose(f); r.status = Status::Error; return r; }

        const uint8_t* chunkData = nullptr;
        size_t chunkLen = 0;
        if (it->codec == 0) {
            chunkData = comp.data();
            chunkLen = comp.size();
        } else {
            if (!inflateZlib(comp.data(), comp.size(), dec, size_t(it->size))) {
                fclose(f);
                r.status = Status::Error;
                return r;
            }
            chunkData = dec.data();
            chunkLen = dec.size();
        }
        if (chunkLen < size_t(it->size)) { fclose(f); r.status = Status::Error; return r; }
        uint64_t lo = std::max(start, it->virt);
        uint64_t hi = std::min(end, it->virt + it->size);
        memcpy(tiled.data() + size_t(lo - start), chunkData + size_t(lo - it->virt), size_t(hi - lo));
        covered = hi;
    }
    fclose(f);
    if (covered != end) { r.status = Status::Error; return r; }

    // Detile -> doğrusal BC blokları
    std::vector<uint8_t> linear;
    if (!detileBlocks(e.width, e.height, eb, e.mode, tiled.data(), tiled.size(), linear)) {
        r.status = Status::Unsupported;
        return r;
    }

    // BC7 / BC1 / BC3 -> 32-bit BGRA
    std::vector<uint8_t> bgra(size_t(e.width) * size_t(e.height) * 4, 255);
    uint8_t blk[16][4];
    for (int by = 0; by < blocksH; ++by) {
        for (int bx = 0; bx < blocksW; ++bx) {
            const uint8_t* bp = linear.data() + (size_t(by) * size_t(blocksW) + size_t(bx)) * size_t(eb);
            if (e.format == 98 || e.format == 99) decodeBc7Block(bp, blk);
            else if (e.format == 71 || e.format == 72) decodeBc1Block(bp, blk);
            else decodeBc3Block(bp, blk);

            for (int py = 0; py < 4; ++py) {
                int y = by * 4 + py;
                if (y >= e.height) break;
                uint8_t* dst = bgra.data() + (size_t(y) * size_t(e.width) + size_t(bx * 4)) * 4;
                int copyW = std::min(4, e.width - bx * 4);
                memcpy(dst, blk[py * 4], size_t(copyW) * 4);
            }
        }
    }

    if (g_cacheDir.empty()) { r.status = Status::Error; return r; }
    std::wstring bmpPath = g_cacheDir + util::toWide(util::fmt("%016llX.bmp", (unsigned long long)uiKey));
    if (!writeBmp32(bmpPath, e.width, e.height, bgra)) { r.status = Status::Error; return r; }

    int tex = createTexture(util::toUtf8(bmpPath).c_str());
    if (tex < 0) { r.status = Status::Error; return r; }
    r.tex = tex;
    r.status = Status::Ok;
    return r;
}

}  // namespace

bool available() { return initPool(); }
size_t indexedCount() { initPool(); return g_entries.size(); }

Result vehicleShowroom(const std::string& modelName) {
    if (modelName.empty() || !initPool()) return Result{Status::NoPool};
    const std::string lo = util::lower(modelName);
    const uint64_t uiKey = util::modelKey("grid_sml_l_veh_" + lo);

    auto cached = g_texCache.find(uiKey);
    if (cached != g_texCache.end()) return cached->second;

    auto it = g_entries.find(uiKey);
    if (it == g_entries.end()) {
        Result nf{Status::NotFound};
        g_texCache[uiKey] = nf;
        return nf;
    }

    Result res = decodeEntry(uiKey, it->second);
    g_texCache[uiKey] = res;
    return res;
}

}  // namespace ttpf
