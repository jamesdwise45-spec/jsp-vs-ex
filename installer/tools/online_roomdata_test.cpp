// Host test of installer/port/jsp/jsp_online_roomdata.cpp (compiled in, with the toolkit's patch 7943 calls and the game's state faked): the
// room tag provider (registered at start; JSP_ROOM_ADVERT off unless 1; JSP_ROOM_MODE, JSP_ROOM_NAME; the host's online name; only shown
// fields, never an address) and the Rooms page's poller (JSP_ROOM_LIST=0 sends nothing; 2 s / 5 s pacing; never during a fight, the first
// call included; numbered requests, a late answer never taken for a newer one; pages; a lost answer; this game's own round trip as the
// ping; the captured server reply read into the model). No game, no server.
#include "../port/jsp/jsp_online_roomdata.cpp"
#include <cstdio>
#include <map>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// ---- fakes (the toolkit keeps only the answer of its current request, by number, as 7943 does) ----
static std::map<std::string, std::string> g_set;
static jsp_m2_advert_fn g_fn;
struct Sent { int start, max, seq; };
static std::vector<Sent> g_sent;
static int g_accept = 1;                 // 0: ps3_np_matching2_list_rooms refuses (not connected, or its own 2 s rule)
static int g_seq = 0, g_done = 0, g_len = 0, g_start = 0, g_rtt = -1;
static std::string g_payload;
static const char* g_name = "carol";
extern "C" {
volatile uint32_t g_hud_calls = 0;
volatile int g_ko_track = 0;
static int g_phase = 0;
void ps3_np_matching2_set_advert_fn(jsp_m2_advert_fn fn) { g_fn = fn; }
int ps3_np_matching2_list_rooms(int start, int max) { if (!g_accept) return 0; ++g_seq; g_sent.push_back({ start, max, g_seq }); return g_seq; }
int ps3_np_matching2_room_list(unsigned char* buf, int cap, int* len, int* start, int* rtt_ms)
{
    if (len) *len = g_len;
    if (start) *start = g_start;
    if (rtt_ms) *rtt_ms = g_rtt;
    if (buf && g_len > 0) { if (cap >= g_len) std::memcpy(buf, g_payload.data(), (size_t)g_len); else if (len) *len = -2; }
    return g_done;
}
const char* np_psnr_online_id(void) { return g_name; }
int jsp_setting_get(const char* key, char* out, int n)
{
    auto it = g_set.find(key);
    if (it == g_set.end()) return 0;
    std::snprintf(out, (size_t)n, "%s", it->second.c_str());
    return 1;
}
int jsp_net_lobby_phase(void) { return g_phase; }
uint32_t jsp_net_build_word(void) { return 0x1234abcdu; }
static int g_native = 1;
int jsp_net_native_rollback(void) { return g_native; }
}
// the answer of request `seq` (0 = the latest)
static void answer(const std::string& payload, int start, int rtt, int seq = 0) { g_done = seq ? seq : g_seq; g_payload = payload; g_len = (int)payload.size(); g_start = start; g_rtt = rtt; }
static std::string unhex(const char* h) { std::string s; for (; h[0] && h[1]; h += 2) { unsigned v; std::sscanf(h, "%2x", &v); s += (char)v; } return s; }
static std::string tag_text() { char b[256]; const int n = g_fn ? g_fn(b, (int)sizeof b) : 0; return n > 0 ? std::string(b, (size_t)n) : std::string(); }
// the same capture as online_rooms_test.cpp (re-psn 0.8.0 searchRooms): 1 alice 2/4 untagged, 2 carol 1/4 tagged 1v1 "Friday" 1234abcd,
// 3 gina 1/4 with a former owner's tag, 4 dave 1/4
static const char* kCaptured =
    "000400040000000000000001616c6963650000000000000000000000020400000000000f004c0000000007005501000361626300000000000000026361726f6c"
    "0000000000000000000000010400000000004b004c000000000700550100036162634a530100376a73723d313b7665723d31323334616263643b6d6f64653d31"
    "76313b72623d313b686f73743d6361726f6c3b6e616d653d467269646179000000000000000367696e610000000000000000000000000104000000000048004c"
    "000000000700550100036162634a530100346a73723d313b7665723d31323334616263643b6d6f64653d3276323b72623d313b686f73743d68616e6b3b6e616d"
    "653d476f6e650000000000000004646176650000000000000000000000000104000000000000";

int main()
{
    // ---- the tag provider: off by default (until the lead's two-copy check), on with JSP_ROOM_ADVERT=1 ----
    CHECK(g_fn == &jsp_room_advert);   // registered before main
    CHECK(tag_text().empty());
    g_set["JSP_ROOM_ADVERT"] = "yes"; CHECK(tag_text().empty());
    g_set["JSP_ROOM_ADVERT"] = "1";
    CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1;host=carol");
    g_native = 0; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=0;host=carol"); g_native = 1;
    g_set["JSP_ROOM_MODE"] = "1v1"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=1v1;rb=1;host=carol");
    g_set["JSP_ROOM_MODE"] = "3v3"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1;host=carol");   // 3v3 is coming later: never tagged
    g_set["JSP_ROOM_MODE"] = "";
    g_set["JSP_ROOM_NAME"] = "Friday fights"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1;host=carol;name=Friday fights");
    for (const char* bad : { "at 192.168.0.12:3658", "192 168 0 12", "c0a8000c", "home.dyndns.org" }) { g_set["JSP_ROOM_NAME"] = bad; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1;host=carol"); }
    g_set.erase("JSP_ROOM_NAME");
    g_name = nullptr; CHECK(tag_text().empty()); g_name = "bad name"; CHECK(tag_text().empty()); g_name = "carol";   // no valid host name: no tag
    g_set["JSP_ROOM_ADVERT"] = "0"; CHECK(tag_text().empty());
    g_set["JSP_ROOM_ADVERT"] = "1"; CHECK(!tag_text().empty());
    { char small[8]; CHECK(jsp_room_advert(small, (int)sizeof small) == 0 && jsp_room_advert(nullptr, 100) == 0); }
    {   // nothing but the shown fields, whatever the settings
        g_set["JSP_ROOM_NAME"] = std::string(200, 'n');
        const std::string t = tag_text();
        CHECK(t.size() <= jor::kAdvertMax && t.find(':') == std::string::npos && jor::parse_advert(t).ok && jor::parse_advert(t).name.size() == jor::kNameMax);
        size_t keys = 0; for (char c : t) keys += c == '=';
        CHECK(keys == 6);   // jsr, ver, mode, rb, host, name
        g_set.erase("JSP_ROOM_NAME");
    }

    // ---- the poller ----
    uint64_t t = 100000;
    g_set["JSP_ROOM_LIST"] = "0";
    CHECK(!jrd::list_enabled() && !jrd::poll(t) && g_sent.empty());
    g_set.erase("JSP_ROOM_LIST");
    CHECK(jrd::list_enabled());
    // the first call cannot tell whether a fight is on: it waits kFightQuietMs
    CHECK(!jrd::poll(t) && g_sent.empty());
    CHECK(!jrd::poll(t + jrd::kFightQuietMs - 1) && g_sent.empty());
    t += jrd::kFightQuietMs;
    CHECK(jrd::poll(t) && g_sent.size() == 1 && g_sent[0].start == 0 && g_sent[0].max == 100 && jrd::list().in_flight());
    CHECK(!jrd::poll(t + 100) && g_sent.size() == 1);                    // one in flight, no answer yet
    answer(unhex(kCaptured), 0, 48);
    CHECK(jrd::poll(t + 200) && jrd::list().has_data() && jrd::list().rooms().size() == 4 && jrd::my_rtt_ms() == 48);
    {
        const std::vector<jor::RoomEntry> v = jrd::list().rooms();
        CHECK(v[2].host == "carol" && v[2].ver == jor::Ver::Match && v[2].rollback && v[0].mode_label() == "?" && !v[0].rollback && !v[3].rollback);
        CHECK(v[1].host == "gina" && !v[1].tagged);   // a former owner's tag
        CHECK(jor::ping_text(jrd::my_rtt_ms(), true) == "~48 ms");
    }
    CHECK(g_sent.size() == 1);
    jrd::poll(t + 3000); CHECK(g_sent.size() == 1);                     // not before 5 s
    jrd::poll(t + 3000, true); CHECK(g_sent.size() == 2);               // Refresh: 2 s after the last is enough
    answer(unhex(kCaptured), 0, 30); jrd::poll(t + 3100);
    CHECK(jrd::my_rtt_ms() == 30);
    jrd::poll(t + 4000, true); CHECK(g_sent.size() == 2);               // Refresh again under 2 s: no
    // never during a fight: the fight HUD drawing, a rollback match running, or the KO tracker
    t += 20000;
    g_hud_calls = g_hud_calls + 1; jrd::poll(t); CHECK(g_sent.size() == 2);
    g_hud_calls = g_hud_calls + 1; jrd::poll(t + 1500); CHECK(g_sent.size() == 2);
    jrd::poll(t + 1500 + jrd::kFightQuietMs); CHECK(g_sent.size() == 3);   // the HUD has been quiet for 2 s
    answer(unhex(kCaptured), 0, 31); jrd::poll(t + 3600);
    t += 20000;
    g_phase = 3; jrd::poll(t, true); CHECK(g_sent.size() == 3); g_phase = 0;
    g_ko_track = 1; jrd::poll(t, true); CHECK(g_sent.size() == 3); g_ko_track = 0;
    jrd::poll(t, true); CHECK(g_sent.size() == 4);
    // an answer during a fight is still read (no request goes out)
    g_ko_track = 1; answer(unhex(kCaptured), 0, 33); CHECK(jrd::poll(t + 100)); g_ko_track = 0;
    CHECK(g_sent.size() == 4 && jrd::my_rtt_ms() == 30);
    // a failed request (no list), then a bad list: the last list stays, with the reason
    t += 20000;
    jrd::poll(t, true); CHECK(g_sent.size() == 5);
    g_done = g_seq; g_len = -1; CHECK(jrd::poll(t + 100) && jrd::list().error() == "no room list from the server" && jrd::list().rooms().size() == 4);
    jrd::poll(t + 2200, true); CHECK(g_sent.size() == 6);
    answer(std::string("\x00\x01\x00\x01", 4), 0, 20); CHECK(jrd::poll(t + 2300) && jrd::list().error() == "the server's room list could not be read");
    // the toolkit refuses: nothing is marked in flight, the next frame tries again
    g_accept = 0; jrd::poll(t + 10000, true); CHECK(g_sent.size() == 6 && !jrd::list().in_flight());
    g_accept = 1; jrd::poll(t + 10016, true); CHECK(g_sent.size() == 7);
    // a lost answer is given up after 10 s and the next request goes; the given-up request's late answer is never taken
    const int lost = g_sent.back().seq;
    jrd::poll(t + 10016 + 9000); CHECK(g_sent.size() == 7 && jrd::list().in_flight());
    jrd::poll(t + 10016 + 10000); CHECK(g_sent.size() == 8 && jrd::list().error() == "no answer from the server");
    answer(std::string("\x00\x00\x00\x00", 4), 0, 5, lost);              // the late reply of the lost request: an empty list
    CHECK(!jrd::poll(t + 10016 + 10100) && jrd::list().rooms().size() == 4 && jrd::list().in_flight());   // not taken: the list is not emptied
    answer(unhex(kCaptured), 0, 29);
    CHECK(jrd::poll(t + 10016 + 10200) && !jrd::list().in_flight() && jrd::list().error().empty() && jrd::my_rtt_ms() == 29);
    // pages: count < total asks for the next page at once
    {
        std::string p; auto put16 = [&](unsigned v) { p += (char)(v >> 8); p += (char)v; };
        put16(250); put16(2);
        for (int i = 0; i < 2; i++) { for (int k = 0; k < 7; k++) p += '\0'; p += (char)(i + 10); p += "pager"; p.append(11, '\0'); p += (char)1; p += (char)4; p.append(4, '\0'); put16(0); }
        jrd::poll(t + 40000);
        const size_t n = g_sent.size();
        answer(p, 0, 25);
        jrd::poll(t + 40100);
        CHECK(g_sent.size() == n + 1 && g_sent.back().start == 2);   // asked at once for the rest
    }
    if (fails) { std::printf("%d failure(s)\n", fails); return 1; }
    std::printf("online_roomdata_test: all passed\n");
    return 0;
}
