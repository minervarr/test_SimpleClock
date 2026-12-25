#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "clock/file_filter.hh"

using namespace sc;

static void testIsAudio() {
    assert(isAudioFile("a.flac"));
    assert(isAudioFile("A.FLAC"));
    assert(isAudioFile("song.Mp3"));
    assert(isAudioFile("x.y.mp3"));
    assert(!isAudioFile("flac"));
    assert(!isAudioFile("a.flac.txt"));
    assert(!isAudioFile("a.wav"));
    assert(!isAudioFile("a.mp33"));
    assert(!isAudioFile(""));
    std::puts("OK isAudioFile");
}

static void testFilterAndSort() {
    std::vector<DirItem> in = {
        {"zeta.mp3", false}, {"Alpha.FLAC", false}, {"notes.txt", false},
        {".hidden.mp3", false}, {".git", true}, {"rock", true},
        {"Albums", true}, {"beta.flac", false}, {"cover.jpg", false},
        {"podcasts", true},
    };
    std::vector<DirItem> out = filterAndSort(in);
    const char* want[] = {"Albums", "podcasts", "rock", "Alpha.FLAC", "beta.flac", "zeta.mp3"};
    assert(out.size() == 6);
    for (size_t i = 0; i < out.size(); ++i) assert(out[i].name == want[i]);
    assert(out[0].isDir && out[2].isDir && !out[3].isDir);
    // a directory named like an audio file stays a directory, first
    out = filterAndSort({{"b.mp3", false}, {"a.mp3", true}});
    assert(out.size() == 2 && out[0].isDir && out[0].name == "a.mp3");
    std::puts("OK filterAndSort");
}

static void testParentWithin() {
    const std::string root = "/storage/emulated/0";
    assert(parentWithin("/storage/emulated/0/Music/Rock", root) == "/storage/emulated/0/Music");
    assert(parentWithin("/storage/emulated/0/Music", root) == root);
    assert(parentWithin("/storage/emulated/0/Music/", root) == root);
    assert(parentWithin(root, root) == root);
    assert(parentWithin(root + "/", root) == root);
    assert(parentWithin(root, root + "/") == root);
    // never above the root, even when given a path outside it
    assert(parentWithin("/storage/emulated", root) == root);
    assert(parentWithin("/", root) == root);
    assert(parentWithin("/storage/emulated/01/x", root) == root);   // prefix, not a child
    assert(parentWithin("/storage/emulated/0/../0/Music", root) == root);
    std::puts("OK parentWithin");
}

int main() {
    testIsAudio();
    testFilterAndSort();
    testParentWithin();
    std::puts("OK file_filter_test");
    return 0;
}
