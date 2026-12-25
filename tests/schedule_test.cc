#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "clock/alarm.hh"
#include "clock/schedule.hh"

using namespace sc;

static void setTz(const char* tz) {
    setenv("TZ", tz, 1);
    tzset();
}

static int64_t at(const TimeConv& tc, int y, int mo, int d, int h, int mi, int s = 0) {
    return tc.toEpochMs(LocalTime{y, mo, d, h, mi, s, 0});
}

static Alarm mk(int id, int h, int m, uint8_t days = 0, bool en = true) {
    Alarm a;
    a.id = id; a.hour = h; a.minute = m; a.days = days; a.enabled = en;
    return a;
}

static void checkLocal(const TimeConv& tc, int64_t ms, int y, int mo, int d, int h, int mi) {
    LocalTime lt = tc.toLocal(ms);
    if (lt.year != y || lt.month != mo || lt.day != d || lt.hour != h || lt.minute != mi) {
        std::fprintf(stderr, "got %04d-%02d-%02d %02d:%02d want %04d-%02d-%02d %02d:%02d\n",
                     lt.year, lt.month, lt.day, lt.hour, lt.minute, y, mo, d, h, mi);
        assert(false);
    }
}

static void testAlarmList() {
    AlarmList l;
    int a = l.add(mk(0, 7, 0));
    int b = l.add(mk(0, 8, 0));
    assert(a != b);
    assert(l.find(a) && l.find(a)->hour == 7);
    Alarm x = *l.find(b); x.hour = 9;
    assert(l.update(x));
    assert(l.find(b)->hour == 9);
    assert(l.remove(a));
    assert(!l.find(a));
    assert(!l.remove(a));
    int c = l.add(mk(0, 1, 0));
    assert(c != a && c != b);   // ids are never reused
    std::puts("OK alarm_list");
}

static void testBasics(const char* tz) {
    setTz(tz);
    TimeConv tc = posixTimeConv();
    // 2026-12-02 is a Wednesday.
    int64_t now = at(tc, 2026, 12, 2, 6, 0);
    assert(tc.toLocal(now).weekday == 2);

    // today, later
    checkLocal(tc, nextFireMs(mk(1, 7, 30), now, tc), 2026, 12, 2, 7, 30);
    // today, passed -> tomorrow
    checkLocal(tc, nextFireMs(mk(1, 5, 0), now, tc), 2026, 12, 3, 5, 0);
    // exactly now -> strictly after, so tomorrow
    checkLocal(tc, nextFireMs(mk(1, 6, 0), now, tc), 2026, 12, 3, 6, 0);
    // disabled
    assert(nextFireMs(mk(1, 7, 0, 0, false), now, tc) == -1);
    // weekday mask: Mon(bit0) + Fri(bit4) from Wednesday -> Friday
    checkLocal(tc, nextFireMs(mk(1, 7, 0, 0x01 | 0x10), now, tc), 2026, 12, 4, 7, 0);
    // today's weekday selected but time passed -> next week
    checkLocal(tc, nextFireMs(mk(1, 5, 0, 0x04 /*Wed*/), now, tc), 2026, 12, 9, 5, 0);
    // Sun -> Mon wrap: Sunday 2026-12-06 23:00, Monday-only alarm at 07:00
    int64_t sun = at(tc, 2026, 12, 6, 23, 0);
    assert(tc.toLocal(sun).weekday == 6);
    checkLocal(tc, nextFireMs(mk(1, 7, 0, 0x01), sun, tc), 2026, 12, 7, 7, 0);
    // Month/year wrap
    int64_t nye = at(tc, 2026, 12, 31, 23, 30);
    checkLocal(tc, nextFireMs(mk(1, 0, 15), nye, tc), 2027, 1, 1, 0, 15);
    std::printf("OK basics %s\n", tz);
}

static void testNextFireGrouping(const char* tz) {
    setTz(tz);
    TimeConv tc = posixTimeConv();
    int64_t now = at(tc, 2026, 12, 2, 6, 0);
    AlarmList l;
    int a = l.add(mk(0, 7, 0));
    int b = l.add(mk(0, 7, 0, 0x7F));
    int c = l.add(mk(0, 8, 0));
    l.add(mk(0, 6, 30, 0, false));   // disabled, ignored

    NextFire nf = nextFire(l, Snooze{}, now, tc);
    checkLocal(tc, nf.atMs, 2026, 12, 2, 7, 0);
    assert(!nf.isSnooze);
    assert(nf.alarmIds.size() == 2);
    assert((nf.alarmIds[0] == a && nf.alarmIds[1] == b) ||
           (nf.alarmIds[0] == b && nf.alarmIds[1] == a));

    // snooze earlier than any alarm wins
    Snooze sn{c, at(tc, 2026, 12, 2, 6, 5)};
    nf = nextFire(l, sn, now, tc);
    assert(nf.isSnooze);
    assert(nf.atMs == sn.untilMs);
    assert(nf.alarmIds.size() == 1 && nf.alarmIds[0] == c);

    // a snooze later than the next alarm does not win
    sn.untilMs = at(tc, 2026, 12, 2, 7, 30);
    nf = nextFire(l, sn, now, tc);
    assert(!nf.isSnooze);
    checkLocal(tc, nf.atMs, 2026, 12, 2, 7, 0);

    // a snooze already in the past is ignored
    sn.untilMs = at(tc, 2026, 12, 2, 5, 0);
    nf = nextFire(l, sn, now, tc);
    assert(!nf.isSnooze);

    // nothing enabled -> -1
    AlarmList empty;
    nf = nextFire(empty, Snooze{}, now, tc);
    assert(nf.atMs == -1 && nf.alarmIds.empty());
    std::printf("OK grouping %s\n", tz);
}

static void testDue(const char* tz) {
    setTz(tz);
    TimeConv tc = posixTimeConv();
    AlarmList l;
    int a = l.add(mk(0, 7, 0));
    int b = l.add(mk(0, 7, 0, 0x04 /*Wed*/));
    l.add(mk(0, 7, 1));
    l.add(mk(0, 7, 0, 0x01 /*Mon only*/));
    l.add(mk(0, 7, 0, 0, false));
    int64_t fire = at(tc, 2026, 12, 2, 7, 0);   // Wednesday
    for (int64_t skew : {0LL, 20000LL, -30000LL, -59000LL}) {
        std::vector<int> due = dueAlarms(l, fire + skew, tc);
        assert(due.size() == 2);
        assert((due[0] == a && due[1] == b) || (due[0] == b && due[1] == a));
    }
    // closer to 07:01 than to 07:00: only the 07:01 alarm (minutes never merge)
    {
        std::vector<int> due = dueAlarms(l, fire + 50000, tc);
        assert(due.size() == 1 && l.find(due[0])->minute == 1);
    }
    // well away from the minute: nothing due
    assert(dueAlarms(l, fire + 5 * 60000, tc).empty());
    std::printf("OK due %s\n", tz);
}

static void testAfterRing() {
    AlarmList l;
    int a = l.add(mk(0, 7, 0));
    int b = l.add(mk(0, 7, 0, 0x1F));
    int c = l.add(mk(0, 9, 0));
    afterRing(l, {a, b});
    assert(!l.find(a)->enabled);
    assert(l.find(b)->enabled);
    assert(l.find(c)->enabled);   // not rung, untouched
    std::puts("OK afterRing");
}

static void testDst() {
    setTz("America/New_York");
    TimeConv tc = posixTimeConv();
    // Spring forward: 2026-03-08 02:00 EST -> 03:00 EDT. 02:30 does not exist.
    int64_t before = at(tc, 2026, 3, 8, 0, 0);
    int64_t f = nextFireMs(mk(1, 2, 30), before, tc);
    checkLocal(tc, f, 2026, 3, 8, 3, 30);
    // and it is that same morning, not skipped to the 9th
    assert(f - before < 4 * 3600000LL);
    // A weekly Sunday alarm also fires that day rather than being skipped.
    checkLocal(tc, nextFireMs(mk(1, 2, 30, 0x40 /*Sun*/), before, tc), 2026, 3, 8, 3, 30);

    // Fall back: 2026-11-01 02:00 EDT -> 01:00 EST. 01:30 happens twice.
    int64_t fb = at(tc, 2026, 11, 1, 0, 0);
    int64_t first = nextFireMs(mk(1, 1, 30), fb, tc);
    checkLocal(tc, first, 2026, 11, 1, 1, 30);
    assert(first - fb == 90 * 60000LL);   // the FIRST (EDT) occurrence
    // after it rings, the next fire is the next day: once, not twice
    int64_t next = nextFireMs(mk(1, 1, 30), first + 1000, tc);
    checkLocal(tc, next, 2026, 11, 2, 1, 30);
    // daily alarm too
    next = nextFireMs(mk(1, 1, 30, 0x7F), first + 1000, tc);
    checkLocal(tc, next, 2026, 11, 2, 1, 30);
    std::puts("OK dst");
}

static void testDueForFire(const char* tz) {
    setTz(tz);
    TimeConv tc = posixTimeConv();
    AlarmList l;
    l.add(mk(0, 7, 0));
    l.add(mk(0, 7, 30));
    const int64_t f0 = at(tc, 2026, 6, 10, 7, 0);
    const int64_t f1 = at(tc, 2026, 6, 10, 7, 30);
    // No snooze: just the alarms due at that minute.
    assert((dueForFire(l, Snooze{}, f0, tc) == std::vector<int>{1}));
    // A matching snooze for alarm 2 rings 2 first, and alarm 1 (due too) follows.
    assert((dueForFire(l, Snooze{2, f0 + 1000}, f0, tc) == std::vector<int>{2, 1}));
    // A snooze for a deleted alarm, or for another time, is ignored.
    assert((dueForFire(l, Snooze{9, f0}, f0, tc) == std::vector<int>{1}));
    assert((dueForFire(l, Snooze{2, f1 + 3600000}, f0, tc) == std::vector<int>{1}));
    // Nothing due and no snooze: empty.
    assert(dueForFire(l, Snooze{}, f0 + 3600000, tc).empty());
    std::printf("OK dueForFire %s\n", tz);
}

int main() {
    testAlarmList();
    testBasics("UTC");
    testBasics("America/New_York");
    testNextFireGrouping("UTC");
    testNextFireGrouping("America/New_York");
    testDue("UTC");
    testDueForFire("UTC");
    testDueForFire("America/New_York");
    testDue("America/New_York");
    testAfterRing();
    testDst();
    assert(kSnoozeMs == 5 * 60 * 1000);
    assert(kRingTimeoutMs == 10 * 60 * 1000);
    std::puts("OK schedule_test");
    return 0;
}
