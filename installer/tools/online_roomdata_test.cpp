// Host test of installer/port/jsp/jsp_online_roomdata.cpp (compiled in, with the toolkit's patch 7943 calls and the game's state faked): the
// room tag provider (registered at start; JSP_ROOM_ADVERT=0, JSP_ROOM_MODE, JSP_ROOM_NAME; only shown fields, never an address) and the
// Rooms page's poller (JSP_ROOM_LIST=0 sends nothing; 2 s / 5 s pacing; never during a fight; pages; a lost answer; this game's own
// round trip as the ping; the captured server reply read into the model). No game, no server.
#include "../port/jsp/jsp_online_roomdata.cpp"
#include <cstdio>
#include <map>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// ---- fakes ----
static std::map<std::string, std::string> g_set;
static jsp_m2_advert_fn g_fn;
struct Sent { int start, max; };
static std::vector<Sent> g_sent;
static int g_accept = 1;                 // what ps3_np_matching2_list_rooms answers
static int g_gen = 0, g_len = 0, g_start = 0, g_rtt = -1;
static std::string g_payload;
extern "C" {
volatile uint32_t g_hud_calls = 0;
volatile int g_ko_track = 0;
static int g_phase = 0;
void ps3_np_matching2_set_advert_fn(jsp_m2_advert_fn fn) { g_fn = fn; }
int ps3_np_matching2_list_rooms(int start, int max) { if (!g_accept) return 0; g_sent.push_back({ start, max }); return 1; }
int ps3_np_matching2_room_list(unsigned char* buf, int cap, int* len, int* start, int* rtt_ms)
{
    if (len) *len = g_len;
    if (start) *start = g_start;
    if (rtt_ms) *rtt_ms = g_rtt;
    if (buf && g_len > 0) { if (cap >= g_len) std::memcpy(buf, g_payload.data(), (size_t)g_len); else if (len) *len = -2; }
    return g_gen;
}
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
static void answer(const std::string& payload, int start, int rtt) { g_gen++; g_payload = payload; g_len = (int)payload.size(); g_start = start; g_rtt = rtt; }
static std::string unhex(const char* h) { std::string s; for (; h[0] && h[1]; h += 2) { unsigned v; std::sscanf(h, "%2x", &v); s += (char)v; } return s; }
static std::string tag_text() { char b[256]; const int n = g_fn ? g_fn(b, (int)sizeof b) : 0; return n > 0 ? std::string(b, (size_t)n) : std::string(); }
// the same capture as online_rooms_test.cpp (re-psn 0.8.0 searchRooms): 1 alice 2/4 untagged, 2 carol 1/4 tagged 1v1 "Friday" 1234abcd, 3 dave 1/4
static const char* kCaptured =
    "000300030000000000000001616c6963650000000000000000000000020400000000000f004c0000000007005501000361626300000000000000026361726f6c"
    "00000000000000000000000104000000000040004c000000000700550100036162634a5301002c6a73723d313b7665723d31323334616263643b6d6f64653d"
    "3176313b72623d313b6e616d653d4672696461790000000000000003646176650000000000000000000000000104000000000000";

int main()
{
    // ---- the tag provider ----
    CHECK(g_fn == &jsp_room_advert);   // registered before main
    CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1");
    g_native = 0; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=0"); g_native = 1;
    g_set["JSP_ROOM_MODE"] = "1v1"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=1v1;rb=1");
    g_set["JSP_ROOM_MODE"] = "3v3"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1");   // 3v3 is coming later: never tagged
    g_set["JSP_ROOM_MODE"] = "";
    g_set["JSP_ROOM_NAME"] = "Friday fights"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1;name=Friday fights");
    g_set["JSP_ROOM_NAME"] = "at 192.168.0.12:3658"; CHECK(tag_text() == "jsr=1;ver=1234abcd;mode=2v2;rb=1");
    g_set.erase("JSP_ROOM_NAME");
    g_set["JSP_ROOM_ADVERT"] = "0"; CHECK(tag_text().empty());
    g_set["JSP_ROOM_ADVERT"] = "1"; CHECK(!tag_text().empty());
    { char small[8]; CHECK(jsp_room_advert(small, (int)sizeof small) == 0 && jsp_room_advert(nullptr, 100) == 0); }
    {   // nothing but the shown fields, whatever the settings
        g_set["JSP_ROOM_NAME"] = std::string(200, 'n');
        const std::string t = tag_text();
        CHECK(t.size() <= jor::kAdvertMax && t.find(':') == std::string::npos && jor::parse_advert(t).ok && jor::parse_advert(t).name.size() == jor::kNameMax);
        size_t keys = 0; for (char c : t) keys += c == '=';
        CHECK(keys == 5);   // jsr, ver, mode, rb, name
        g_set.erase("JSP_ROOM_NAME");
    }

    // ---- the poller ----
    uint64_t t = 100000;
    g_set["JSP_ROOM_LIST"] = "0";
    CHECK(!jrd::list_enabled() && !jrd::poll(t) && g_sent.empty());
    g_set.erase("JSP_ROOM_LIST");
    CHECK(jrd::list_enabled());
    CHECK(jrd::poll(t) && g_sent.size() == 1 && g_sent[0].start == 0 && g_sent[0].max == 100 && jrd::list().in_flight());
    CHECK(!jrd::poll(t + 100) && g_sent.size() == 1);                    // one in flight
    answer(unhex(kCaptured), 0, 48);
    CHECK(jrd::poll(t + 200) && jrd::list().has_data() && jrd::list().rooms().size() == 3 && jrd::my_rtt_ms() == 48);
    {
        const std::vector<jor::RoomEntry> v = jrd::list().rooms();
        CHECK(v[1].host == "carol" && v[1].ver == jor::Ver::Match && v[1].rollback && v[0].mode_label() == "?" && !v[0].rollback && !v[2].rollback);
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
    g_gen++; g_len = -1; CHECK(jrd::poll(t + 100) && jrd::list().error() == "no room list from the server" && jrd::list().rooms().size() == 3);
    jrd::poll(t + 2200, true); CHECK(g_sent.size() == 6);
    answer(std::string("\x00\x01\x00\x01", 4), 0, 20);   // count 1, no entry CHECK(jrd::poll(t + 2300) && jrd::list().error() == "the server's room list could not be read");
    // the toolkit refuses (not connected, or its own 2 s rule): nothing is marked in flight, the next frame tries again
    g_accept = 0; jrd::poll(t + 10000, true); CHECK(g_sent.size() == 6 && !jrd::list().in_flight());
    g_accept = 1; jrd::poll(t + 10016, true); CHECK(g_sent.size() == 7);
    // a lost answer is given up after 10 s, and the next request goes
    jrd::poll(t + 10016 + 9000); CHECK(g_sent.size() == 7 && jrd::list().in_flight());
    jrd::poll(t + 10016 + 10000); CHECK(g_sent.size() == 8 && jrd::list().error() == "no answer from the server");
    // pages: count < total asks for the next page at once
    {
        std::string p; auto put16 = [&](unsigned v) { p += (char)(v >> 8); p += (char)v; };
        put16(250); put16(2);
        for (int i = 0; i < 2; i++) { for (int k = 0; k < 7; k++) p += '\0'; p += (char)(i + 10); p += "pager"; p.append(11, '\0'); p += (char)1; p += (char)4; p.append(4, '\0'); put16(0); }
        answer(p, 0, 25);
        jrd::poll(t + 30000);
        CHECK(g_sent.size() == 9 && g_sent[8].start == 2);   // asked at once for the rest
    }
    if (fails) { std::printf("%d failure(s)\n", fails); return 1; }
    std::printf("online_roomdata_test: all passed\n");
    return 0;
}
