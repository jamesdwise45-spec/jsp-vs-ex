// Host test of installer/port/jsp/jsp_online_recent.h: the Recent opponents store. Opt-in switch, newest first, one entry per name and server,
// the cap, refused names, no IP literal ever stored, the file round trip (bad lines skipped, a hand edit cannot smuggle an address), the invite key.
// No game; one file in $TMPDIR (argv[1]).
#include "../port/jsp/jsp_online_recent.h"
#include <cstdio>
#include <string>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jorc;
using jor::Mode;

int main(int argc, char** argv)
{
    // switches
    CHECK(!enabled(nullptr) && !enabled("") && !enabled("0") && enabled("1") && !enabled("10") && !enabled("yes"));
    CHECK(cap_of(nullptr) == kDefaultCap && cap_of("5") == 5 && cap_of("0") == kDefaultCap && cap_of("21") == kDefaultCap && cap_of("7x") == kDefaultCap && cap_of("20") == 20);
    // names
    CHECK(valid_name("Bob") && valid_name("a_b-c9") && !valid_name("") && !valid_name("seventeen_chars_x") && !valid_name("bad name") && !valid_name("x|y"));
    CHECK(player_name("Bob-rb") == "Bob" && player_name("Bob") == "Bob" && player_name("LongNamePla-1a2b").empty());
    // server tag and label: no IP literal is ever a label
    CHECK(server_tag("Play.Example.org") == server_tag("play.example.org:36100") && server_tag("play.example.org") != server_tag("other.org") && server_tag("").empty());
    CHECK(server_label("Play.Example.org:36100") == "play.example.org" && server_label("myserver") == "myserver" && server_label("localhost:36200") == "localhost");
    CHECK(server_label("203.0.113.7").empty() && server_label("203.0.113.7:36100").empty() && server_label("[2001:db8::1]:36100").empty() && server_label("2001:db8::1").empty());
    CHECK(server_label("fe80::abcd").empty() && server_label("0x7f.1").empty() && server_label("a.0x7f").empty() && server_label("bad host").empty());
    // invite key: the same on both PCs, differs per pair and per server
    CHECK(invite_key("Alice", "bob", "s.org") == invite_key("BOB", "alice", "S.org:36100"));
    CHECK(invite_key("Alice", "Bob", "s.org") != invite_key("Alice", "Carol", "s.org") && invite_key("Alice", "Bob", "s.org") != invite_key("Alice", "Bob", "t.org"));
    // when
    CHECK(when_text(1000, 1030) == "just now" && when_text(1000, 1000 + 300) == "5 min ago" && when_text(1000, 1000 + 7200) == "2 h ago");
    CHECK(when_text(1000, 1000 + 90000) == "yesterday" && when_text(1000, 1000 + 4 * 86400) == "4 days ago" && when_text(1000, 1000 + 90 * 86400) == "a while ago" && when_text(2000, 1000) == "just now");

    // the store
    RecentStore st(3);
    CHECK(st.add("Bob", Mode::M1v1, 100, "s.org", 41, "Me"));
    CHECK(st.add("Carol-rb", Mode::M2v2, 200, "s.org", 42, "Me"));
    CHECK(!st.add("me", Mode::M1v1, 250, "s.org", 42, "Me"));        // this player
    CHECK(!st.add("Me", Mode::M1v1, 250, "s.org", 42, "Me-rb"));
    CHECK(!st.add("bad name", Mode::M1v1, 250, "s.org", 42, "Me"));
    CHECK(!st.add("Dan", Mode::M1v1, 250, "", 42, "Me"));            // no server
    CHECK(st.list().size() == 2 && st.list()[0].name == "Carol" && st.list()[1].name == "Bob");
    CHECK(st.add("bob", Mode::M2v2, 300, "S.ORG:36100", 43, "Me"));  // the same player again: moved to the top, refreshed
    CHECK(st.list().size() == 2 && st.list()[0].name == "bob" && st.list()[0].when == 300 && st.list()[0].mode == Mode::M2v2 && st.list()[0].room == 43);
    CHECK(st.add("Bob", Mode::M1v1, 310, "other.net", 7, "Me"));     // the same name on another server is another entry
    CHECK(st.add("Eve", Mode::M3v3, 400, "203.0.113.9", 8, "Me"));   // a server by address: tag only, no label
    CHECK(st.list().size() == 3 && st.list()[0].name == "Eve" && st.list()[0].server_label.empty() && st.list()[0].server_tag == server_tag("203.0.113.9"));
    CHECK(st.list()[2].name == "bob");                               // Carol fell off (cap 3)
    CHECK(st.on_server("s.org").size() == 1 && st.on_server("other.net").size() == 1);
    // nothing of an address in the file
    const std::string text = st.serialize();
    CHECK(text.find("203.0.113.9") == std::string::npos && text.find("v1|Eve|3v3|400|") != std::string::npos);
    // file round trip
    RecentStore back(3);
    CHECK(back.parse(text) == 3 && back.list()[0].name == "Eve" && back.list()[0].mode == Mode::M3v3 && back.list()[1].server_label == "other.net" && back.list()[2].room == 43);
    // a hand-edited file: bad lines skipped, an address label dropped, duplicates once, at most the cap
    const std::string edited =
        "# comment\r\n"
        "v1|Ann|1v1|10|0123abcd|10.0.0.5|1\r\n"      // an IP label: the entry stays, the label goes
        "v1|Ann|2v2|11|0123abcd|x.org|2\n"           // a duplicate of Ann on that server
        "v2|New|1v1|1|0123abcd||1\n"                 // another version
        "v1|bad name|1v1|1|0123abcd||1\n"
        "v1|Bo|1v1|-5|0123abcd||1\n"                 // a negative time
        "v1|Bo|1v1|5|0123ABCD||1\n"                  // tag not lower hex
        "v1|Bo|1v1|5|0123abc||1\n"                   // tag too short
        "v1|Bo|1v1|5|0123abcd||1|extra\n"
        "v1|Cy|4v4|5|0123abcd||1\n"                  // unknown mode: kept as Unknown
        "v1|Di|1v1|5|0123abcd|d.org|0\n"
        "v1|Ed|1v1|5|0123abcd|e.org|0\n";
    RecentStore ed(3);
    CHECK(ed.parse(edited) == 3);
    CHECK(ed.list()[0].name == "Ann" && ed.list()[0].server_label.empty() && ed.list()[1].name == "Cy" && ed.list()[1].mode == Mode::Unknown && ed.list()[2].name == "Di");
    ed.forget("ann", "0123abcd");
    CHECK(ed.list().size() == 2 && ed.list()[0].name == "Cy");
    ed.clear();
    CHECK(ed.list().empty() && ed.serialize().find("v1|") == std::string::npos);
    // the file on disk
    if (argc > 1) {
        const std::string path = std::string(argv[1]) + "/" + kFileName;
        CHECK(st.save_file(path));
        CHECK(st.save_file(path));   // over an existing file
        RecentStore f(kDefaultCap);
        CHECK(f.load_file(path) && f.list().size() == 3 && f.list()[0].name == "Eve");
        RecentStore none;
        CHECK(!none.load_file(path + ".missing") && none.list().empty());
        std::FILE* t = std::fopen((path + ".tmp").c_str(), "rb");
        CHECK(!t);
        if (t) std::fclose(t);
        std::remove(path.c_str());
    }
    CHECK(RecentStore(0).cap() == 1 && RecentStore(99).cap() == kMaxCap);
    if (fails) { std::printf("%d failure(s)\n", fails); return 1; }
    std::printf("online_recent_test: all passed\n");
    return 0;
}
