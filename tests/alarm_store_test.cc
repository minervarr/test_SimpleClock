#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>

#include "clock/alarm_store.hh"

using namespace sc;

static Alarm mk(int h, int m, uint8_t days, bool en, std::string sound, std::string label) {
    Alarm a;
    a.hour = h; a.minute = m; a.days = days; a.enabled = en;
    a.sound = std::move(sound); a.label = std::move(label);
    return a;
}

static bool same(const AlarmList& a, const AlarmList& b) {
    if (a.nextId != b.nextId || a.items.size() != b.items.size()) return false;
    for (size_t i = 0; i < a.items.size(); ++i) {
        const Alarm &x = a.items[i], &y = b.items[i];
        if (x.id != y.id || x.hour != y.hour || x.minute != y.minute || x.days != y.days ||
            x.enabled != y.enabled || x.sound != y.sound || x.label != y.label)
            return false;
    }
    return true;
}

static void testRoundTrip() {
    AlarmList l;
    l.add(mk(7, 0, 0x1F, true, "", "Work days"));
    l.add(mk(9, 30, 0, false, "/storage/emulated/0/Music/my song.flac", "100% awake\nreally"));
    l.add(mk(0, 5, 0x7F, true, "", ""));                         // empty label
    l.add(mk(23, 59, 0x60, true, "", "café ☕ 早上好 %20"));       // UTF-8 and a literal %20
    l.remove(2);
    std::string s = serialize(l);
    assert(s.rfind("simpleclock-alarms v1\n", 0) == 0);
    AlarmList out;
    assert(parse(s, out));
    assert(same(l, out));
    assert(out.nextId == 5);   // nextId preserved even though id 2 was removed
    // the serialized form is stable
    assert(serialize(out) == s);
    std::puts("OK round_trip");
}

static void testFormat() {
    AlarmList l;
    l.add(mk(7, 0, 31, true, "", "Work days"));
    std::string s = serialize(l);
    assert(s == "simpleclock-alarms v1\nnext 2\n1 07 00 31 1 - Work%20days\n");
    std::puts("OK format");
}

static void testEmpty() {
    AlarmList l;
    std::string s = serialize(l);
    AlarmList out;
    out.add(Alarm{});   // must be replaced, not appended to
    assert(parse(s, out));
    assert(out.items.empty());
    assert(out.nextId == 1);
    std::puts("OK empty");
}

static void expectFail(const std::string& s) {
    AlarmList out;
    out.add(Alarm{});
    bool ok = parse(s, out);
    if (ok) std::fprintf(stderr, "unexpectedly parsed: [%s]\n", s.c_str());
    assert(!ok);
    assert(out.items.empty());
    assert(out.nextId == 1);
}

static void testCorrupt() {
    expectFail("");
    expectFail("simpleclock-alarms v2\nnext 1\n");
    expectFail("garbage\n");
    expectFail("simpleclock-alarms v1\n");                          // no next line
    expectFail("simpleclock-alarms v1\nnext x\n");
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31\n");      // truncated line
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31 1\n");    // no sound field
    expectFail("simpleclock-alarms v1\nnext 4\n3 24 00 31 1 -\n");  // hour out of range
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 60 31 1 -\n");  // minute out of range
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 128 1 -\n"); // mask out of range
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31 2 -\n");  // enabled not 0/1
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31 1 - a b\n");   // extra field
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31 1 - bad%2\n"); // broken escape
    expectFail("simpleclock-alarms v1\nnext 4\n3 07 00 31 1 -\n3 08 00 0 1 -\n");  // dup id
    std::puts("OK corrupt");
}

static void testSnooze() {
    Snooze s{3, 1765000000123LL};
    Snooze o;
    assert(parseSnooze(serializeSnooze(s), o));
    assert(o.alarmId == 3 && o.untilMs == 1765000000123LL);
    assert(!parseSnooze("", o));
    assert(!parseSnooze("x y\n", o));
    assert(!parseSnooze("3\n", o));
    std::puts("OK snooze");
}

int main() {
    testRoundTrip();
    testFormat();
    testEmpty();
    testCorrupt();
    testSnooze();
    std::puts("OK alarm_store_test");
    return 0;
}
