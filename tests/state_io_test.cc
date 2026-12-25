#undef NDEBUG
#include <sys/stat.h>
#include <unistd.h>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "clock/state_io.hh"

using namespace sc;

int main() {
    char tmpl[] = "/tmp/clock_state_XXXXXX";
    assert(mkdtemp(tmpl));
    const std::string dir = std::string(tmpl) + "/";

    // Missing files: empty state.
    State st = loadState(dir);
    assert(st.alarms.items.empty() && st.snooze.alarmId < 0);

    // Round trip.
    Alarm a; a.hour = 7; a.minute = 5; a.days = 0; a.enabled = true; a.label = "a b";
    st.alarms.add(a);
    st.snooze = Snooze{1, 123456};
    assert(saveAlarms(dir, st.alarms) && saveSnooze(dir, st.snooze));
    State r = loadState(dir);
    assert(r.alarms.items.size() == 1 && r.alarms.items[0].label == "a b");
    assert(r.snooze.alarmId == 1 && r.snooze.untilMs == 123456);

    // A snooze pointing at a deleted alarm is dropped.
    assert(saveSnooze(dir, Snooze{42, 5}));
    assert(loadState(dir).snooze.alarmId < 0);

    // A cleared snooze removes the file.
    assert(saveSnooze(dir, Snooze{}));
    assert(access((dir + "snooze.txt").c_str(), F_OK) != 0);

    // Corrupt alarms.txt: kept as .bad, state empty.
    { std::ofstream f(dir + "alarms.txt"); f << "garbage"; }
    assert(loadState(dir).alarms.items.empty());
    assert(access((dir + "alarms.txt.bad").c_str(), F_OK) == 0);
    assert(access((dir + "alarms.txt").c_str(), F_OK) != 0);

    std::printf("OK state_io\n");
    return 0;
}
