#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>

#include "clock/tone.hh"

using namespace sc;

static std::vector<int16_t> renderAll(int frames, int ch, int sr) {
    std::vector<int16_t> v((size_t)frames * ch);
    int64_t phase = 0;
    renderTone(v.data(), frames, ch, sr, phase);
    return v;
}

static void testChunked(int sr, int ch) {
    const int total = sr * 3;
    std::vector<int16_t> one = renderAll(total, ch, sr);
    std::vector<int16_t> chunked((size_t)total * ch);
    int64_t phase = 0;
    const int sizes[] = {1, 7, 4096, 333, 1, 12345};
    int pos = 0, i = 0;
    while (pos < total) {
        int n = sizes[i++ % 6];
        if (pos + n > total) n = total - pos;
        renderTone(chunked.data() + (size_t)pos * ch, n, ch, sr, phase);
        pos += n;
    }
    assert(one == chunked);
    std::printf("OK chunked %d/%d\n", sr, ch);
}

static void testShape(int sr) {
    const int ch = 2;
    const int period = sr * 14 / 10;   // 1.4 s
    std::vector<int16_t> v = renderAll(period * 2, ch, sr);
    int peak = 0;
    for (int16_t s : v) peak = std::max(peak, std::abs((int)s));
    assert(peak <= 16384);            // 0.5 FS + ε
    assert(peak > 16000);             // and it actually reaches ~0.5 FS
    const int slot = sr / 10;         // 100 ms
    for (int f = 0; f < period * 2; ++f) {
        const int p = f % period;
        const int k = p / slot;
        const bool beep = k < 8 && (k % 2 == 0);
        const int16_t l = v[(size_t)f * ch], r = v[(size_t)f * ch + 1];
        assert(l == r);               // all channels identical
        if (!beep) assert(l == 0);    // gaps and the tail are exactly silent
    }
    // every beep has energy
    for (int k = 0; k < 8; k += 2) {
        int e = 0;
        for (int q = 0; q < slot; ++q) e = std::max(e, std::abs((int)v[(size_t)(k * slot + q) * ch]));
        assert(e > 16000);
    }
    // the pattern repeats with a period of exactly 1.4 s
    for (int f = 0; f < period; ++f) assert(v[(size_t)f * ch] == v[(size_t)(f + period) * ch]);
    // raised-cosine edges: the first and last sample of a beep are ~0 (no click)
    assert(std::abs((int)v[0]) < 50);
    assert(std::abs((int)v[(size_t)(slot - 1) * ch]) < 200);
    std::printf("OK shape %d\n", sr);
}

int main() {
    testChunked(48000, 2);
    testChunked(44100, 1);
    testShape(48000);
    testShape(44100);
    std::puts("OK tone_test");
    return 0;
}
