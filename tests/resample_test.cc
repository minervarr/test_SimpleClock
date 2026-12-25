#undef NDEBUG
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "clock/resample.hh"

using namespace sc;

static std::vector<int16_t> sine(int frames, int ch, int rate, double hz, double amp) {
    std::vector<int16_t> v((size_t)frames * ch);
    for (int f = 0; f < frames; ++f)
        for (int c = 0; c < ch; ++c)
            v[(size_t)f * ch + c] = (int16_t)std::lround(amp * std::sin(2 * M_PI * hz * f / rate + c));
    return v;
}

static void testPassThrough() {
    std::vector<int16_t> in = sine(1000, 2, 48000, 440, 20000);
    LinearResampler r(48000, 48000, 2);
    std::vector<int16_t> out;
    r.process(in.data(), 500, out);
    r.process(in.data() + 1000, 500, out);
    assert(out == in);
    std::puts("OK pass_through");
}

static void testFrameCounts() {
    const int ch = 2;
    std::vector<int16_t> in = sine(44100 * 2, ch, 44100, 440, 20000);
    LinearResampler r(44100, 48000, ch);
    std::vector<int16_t> out;
    size_t consumed = 0, produced = 0;
    const int chunks[] = {4096, 1, 777, 44100, 12};
    int i = 0;
    while (consumed < in.size() / ch) {
        int n = chunks[i++ % 5];
        if (consumed + n > in.size() / ch) n = (int)(in.size() / ch - consumed);
        const size_t before = out.size() / ch;
        r.process(in.data() + consumed * ch, n, out);
        const size_t got = out.size() / ch - before;
        consumed += n;
        produced += got;
        // Cumulative output tracks the input within ±1 frame. Linear interpolation needs
        // the NEXT input frame, so the last consumed frame is not yet usable: the ideal
        // is (consumed - 1) * 48000/44100 output frames.
        const double ideal = (double)(consumed - 1) * 48000.0 / 44100.0;
        assert(std::fabs((double)produced - ideal) <= 1.0 + 1e-9);
    }
    std::puts("OK frame_counts");
}

static void testChunkedEqualsOneShot(int inRate, int outRate) {
    const int ch = 2;
    std::vector<int16_t> in = sine(30000, ch, inRate, 1000, 30000);
    LinearResampler a(inRate, outRate, ch), b(inRate, outRate, ch);
    std::vector<int16_t> one, chunked;
    a.process(in.data(), 30000, one);
    int pos = 0, k = 0;
    const int sizes[] = {1, 3, 1000, 7, 4096, 2};
    while (pos < 30000) {
        int n = sizes[k++ % 6];
        if (pos + n > 30000) n = 30000 - pos;
        b.process(in.data() + (size_t)pos * ch, n, chunked);
        pos += n;
    }
    assert(one == chunked);
    std::printf("OK chunked %d->%d\n", inRate, outRate);
}

static void testFullScale() {
    // Alternating ±full scale: interpolation must stay within the endpoints.
    const int ch = 1;
    std::vector<int16_t> in(5000);
    for (size_t i = 0; i < in.size(); ++i) in[i] = (i % 2) ? 32767 : -32768;
    for (int outRate : {48000, 22050, 96000, 44100 + 1}) {
        LinearResampler r(44100, outRate, ch);
        std::vector<int16_t> out;
        r.process(in.data(), (int)in.size(), out);
        assert(!out.empty());
        for (int16_t s : out) assert(s >= -32768 && s <= 32767);
    }
    // constant full scale stays exactly full scale
    std::vector<int16_t> hi(2000, 32767), lo(2000, -32768);
    LinearResampler r1(44100, 48000, 1), r2(96000, 48000, 1);
    std::vector<int16_t> o1, o2;
    r1.process(hi.data(), 2000, o1);
    r2.process(lo.data(), 2000, o2);
    for (int16_t s : o1) assert(s == 32767);
    for (int16_t s : o2) assert(s == -32768);
    std::puts("OK full_scale");
}

int main() {
    testPassThrough();
    testFrameCounts();
    testChunkedEqualsOneShot(44100, 48000);
    testChunkedEqualsOneShot(96000, 48000);
    testChunkedEqualsOneShot(48000, 44100);
    testFullScale();
    std::puts("OK resample_test");
    return 0;
}
