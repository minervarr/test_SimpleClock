#undef NDEBUG
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <unistd.h>
#include <string>

#include "clock/speak.hh"

using namespace sc;

static void setTz(const char* tz) { setenv("TZ", tz, 1); tzset(); }

static int64_t at(const TimeConv& tc, int y, int mo, int d, int h, int mi, int s = 0) {
    return tc.toEpochMs(LocalTime{y, mo, d, h, mi, s, 0});
}

static void checkLocal(const TimeConv& tc, int64_t ms, int d, int h, int mi) {
    LocalTime l = tc.toLocal(ms);
    if (l.day != d || l.hour != h || l.minute != mi) {
        std::fprintf(stderr, "got day %d %02d:%02d want day %d %02d:%02d\n", l.day, l.hour,
                     l.minute, d, h, mi);
        assert(false);
    }
}

static SpeakSettings on(int from = 7 * 60, int to = 22 * 60) {
    SpeakSettings s;
    s.enabled = true; s.fromMin = from; s.toMin = to;
    return s;
}

static void testWindow() {
    assert(inSpeakWindow(420, 1320, 420));      // inclusive start
    assert(inSpeakWindow(420, 1320, 1320));     // inclusive end
    assert(!inSpeakWindow(420, 1320, 419));
    assert(!inSpeakWindow(420, 1320, 1321));
    assert(inSpeakWindow(1320, 360, 1380));     // 22:00-06:00 wraps: 23:00 in
    assert(inSpeakWindow(1320, 360, 0));
    assert(inSpeakWindow(1320, 360, 360));
    assert(!inSpeakWindow(1320, 360, 720));     // noon out
    assert(inSpeakWindow(600, 600, 5));         // from == to: always
    std::puts("OK window");
}

static void testNext(const char* tz) {
    setTz(tz);
    TimeConv tc = posixTimeConv();
    SpeakSettings s = on();
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 14, 14, 59), tc), 2, 14, 15);
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 14, 15, 0), tc), 2, 14, 30);  // strictly after
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 14, 59, 0), tc), 2, 15, 0);
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 22, 0, 0), tc), 3, 7, 0);     // after window end
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 21, 50, 0), tc), 2, 22, 0);   // end slot spoken
    checkLocal(tc, nextSpeakMs(s, at(tc, 2026, 12, 2, 3, 10, 0), tc), 2, 7, 0);     // before window
    SpeakSettings w = on(22 * 60, 6 * 60);                                          // wrap
    checkLocal(tc, nextSpeakMs(w, at(tc, 2026, 12, 2, 12, 0, 0), tc), 2, 22, 0);
    checkLocal(tc, nextSpeakMs(w, at(tc, 2026, 12, 2, 23, 50, 0), tc), 3, 0, 0);
    SpeakSettings off = on(); off.enabled = false;
    assert(nextSpeakMs(off, at(tc, 2026, 12, 2, 8, 0, 0), tc) == -1);
    SpeakSettings none = on(7 * 60 + 1, 7 * 60 + 9);   // no quarter inside
    assert(nextSpeakMs(none, at(tc, 2026, 12, 2, 8, 0, 0), tc) == -1);
    std::printf("OK next %s\n", tz);
}

static void testDst() {
    setTz("America/New_York");
    TimeConv tc = posixTimeConv();
    SpeakSettings s = on(0, 0);   // always
    // Spring forward 2026-03-08: 02:00 -> 03:00. After 01:45 comes 03:00.
    int64_t a = nextSpeakMs(s, at(tc, 2026, 3, 8, 1, 45, 0), tc);
    checkLocal(tc, a, 8, 3, 0);
    // Fall back 2026-11-01: 02:00 -> 01:00. Must keep increasing and never stall.
    int64_t t = at(tc, 2026, 11, 1, 0, 0, 0);
    for (int i = 0; i < 20; ++i) {
        int64_t n = nextSpeakMs(s, t, tc);
        assert(n > t && n - t <= 2 * 3600 * 1000LL);
        t = n;
    }
    std::puts("OK dst");
}

static void testClips() {
    auto eq = [](int h, int m, std::vector<std::string> want) {
        assert(clipsFor(h, m) == want);
    };
    eq(0, 0, {"son_las", "h00", "horas", "y", "h00", "minutos"});
    eq(1, 15, {"son_las", "h01", "horas", "y", "h15", "minutos"});
    eq(7, 30, {"son_las", "h07", "horas", "y", "treinta", "minutos"});
    eq(12, 0, {"son_las", "h12", "horas", "y", "h00", "minutos"});
    eq(13, 45, {"son_las", "h13", "horas", "y", "cuarenta", "y", "h05", "minutos"});
    eq(23, 30, {"son_las", "h23", "horas", "y", "treinta", "minutos"});
    eq(14, 16, {"son_las", "h14", "horas", "y", "h15", "minutos"});  // late alarm: same quarter
    const auto all = allClipNames();
    assert(all.size() == 30);
    for (int h = 0; h < 24; ++h)
        for (int m = 0; m < 60; m += 15)
            for (const std::string& c : clipsFor(h, m))
                assert(std::find(all.begin(), all.end(), c) != all.end());
    std::puts("OK clips");
}

static void testShould() {
    SpeakSettings s = on();
    LocalTime in{2026, 12, 2, 14, 15, 0, 2}, out{2026, 12, 2, 3, 15, 0, 2};
    assert(shouldSpeak(s, in, false, false, false));
    assert(!shouldSpeak(s, in, true, false, false));    // screen on
    assert(!shouldSpeak(s, in, false, true, false));    // alarm ringing
    assert(!shouldSpeak(s, in, false, false, true));    // in a call
    assert(!shouldSpeak(s, out, false, false, false));  // outside window
    s.enabled = false;
    assert(!shouldSpeak(s, in, false, false, false));
    std::puts("OK should");
}

static void testStore() {
    SpeakSettings s = on(22 * 60, 6 * 60);
    s.voiceDir = "/sdcard/my voice/100%";
    SpeakSettings r;
    assert(parseSpeak(serializeSpeak(s), r));
    assert(r.enabled && r.fromMin == 1320 && r.toMin == 360 && r.voiceDir == s.voiceDir);
    SpeakSettings e;
    assert(parseSpeak(serializeSpeak(e), r) && !r.enabled && r.voiceDir.empty());
    assert(!parseSpeak("", r));
    assert(!parseSpeak("simpleclock-speak v2\nenabled 1\nfrom 1\nto 2\ndir -\n", r));
    assert(!parseSpeak("simpleclock-speak v1\nenabled 1\nfrom 1\nto 2\n", r));        // truncated
    assert(!parseSpeak("simpleclock-speak v1\nenabled 1\nfrom 1440\nto 2\ndir -\n", r));
    assert(!parseSpeak("simpleclock-speak v1\nenabled 2\nfrom 1\nto 2\ndir -\n", r));
    assert(!parseSpeak("simpleclock-speak v1\nenabled 1\nfrom 1\nto 2\ndir %zz\n", r));
    assert(!r.enabled);   // failure leaves the default
    const std::string dir = "/tmp/speak_test_dir_" + std::to_string(::getpid()) + "/";
    std::string cmd = "mkdir -p " + dir;
    assert(std::system(cmd.c_str()) == 0);
    assert(!loadSpeak(dir).enabled);              // missing = default
    assert(saveSpeak(dir, s));
    assert(loadSpeak(dir).voiceDir == s.voiceDir);
    cmd = "rm -rf " + dir;
    (void)std::system(cmd.c_str());
    std::puts("OK store");
}

int main() {
    testWindow();
    testNext("UTC");
    testNext("America/New_York");
    testDst();
    testClips();
    testShould();
    testStore();
    return 0;
}
