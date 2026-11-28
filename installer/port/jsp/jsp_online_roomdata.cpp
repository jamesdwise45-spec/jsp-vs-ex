// jsp_online_roomdata.cpp -- ENHANCEMENT (online menus, layout B data): the room tag provider and the Rooms page's room list poller over toolkit
// patch 7943. See jsp_online_roomdata.h for the switches and the rules. Host test: installer/tools/online_roomdata_test.cpp.
#include "jsp_online_roomdata.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// the toolkit (patch 7943, sceNpMatching2.h); declared here so this file needs no toolkit header
extern "C" {
typedef int (*jsp_m2_advert_fn)(char* out, int cap);
void ps3_np_matching2_set_advert_fn(jsp_m2_advert_fn fn);
int  ps3_np_matching2_list_rooms(int start, int max);
int  ps3_np_matching2_room_list(unsigned char* buf, int cap, int* len, int* start, int* rtt_ms);
const char* np_psnr_online_id(void);                      // np_psnr.h: this player's online name (the room's owner name on the server)
// the port
int jsp_setting_get(const char* key, char* out, int n);   // jsp_settings.cpp
extern volatile uint32_t g_hud_calls;                     // jsp_game.cpp: calls of the fight HUD draw
extern volatile int g_ko_track;                           // jsp_game.cpp: a rollback match is tracked
int jsp_net_lobby_phase(void);                            // jsp_net_game.cpp: 3 = a rollback match runs
uint32_t jsp_net_build_word(void);                        // jsp_net_game.cpp: the rollback build word (mods folded in)
int jsp_net_native_rollback(void);                        // jsp_net_game.cpp: native-room rollback is on
}

namespace {

std::string setting(const char* key)
{
    char b[96] = {};
    return jsp_setting_get(key, b, (int)sizeof b) ? std::string(b) : std::string();
}
bool setting_on(const char* key) { const std::string v = setting(key); return jrd::switch_on(v.empty() ? nullptr : v.c_str()); }
bool setting_is_1(const char* key) { return setting(key) == "1"; }
int max_players_setting()
{
    const std::string v = setting("JSP_ROLLBACK_MAX_PLAYERS");
    const int n = v.empty() ? 2 : std::atoi(v.c_str());
    return n < 2 || n > 4 ? 2 : n;   // jsp4::max_players
}

struct Poller {
    jor::RoomList list;
    jor::RttWindow rtt;
    std::vector<unsigned char> buf = std::vector<unsigned char>(65536);
    int seq = 0;                // the number of our request in flight (ps3_np_matching2_list_rooms), 0 = none
    uint32_t hud_seen = 0; uint64_t hud_at = 0; bool hud_init = false;
};
Poller& P() { static Poller p; return p; }

bool fight_on(Poller& p, uint64_t now)
{
    const uint32_t h = g_hud_calls;
    if (!p.hud_init) { p.hud_init = true; p.hud_seen = h; p.hud_at = now ? now : 1; }   // the first call cannot tell: taken as a fight for kFightQuietMs
    else if (h != p.hud_seen) { p.hud_seen = h; p.hud_at = now ? now : 1; }
    return g_ko_track != 0 || jsp_net_lobby_phase() == 3 || (p.hud_at && now - p.hud_at < jrd::kFightQuietMs);
}

// registered before main (the toolkit only stores the pointer)
const bool g_registered = (ps3_np_matching2_set_advert_fn(&jsp_room_advert), true);

}  // namespace

extern "C" int jsp_room_advert(char* out, int cap)
{
    if (!out || cap <= 0) return 0;
    const char* host = np_psnr_online_id();
    const std::string t = jrd::advert_text(setting_is_1(jrd::kKeyAdvert), jsp_net_build_word(), setting(jrd::kKeyMode), jsp_net_native_rollback() != 0,
                                           host ? std::string(host) : std::string(), setting(jrd::kKeyName));
    if (t.empty() || (int)t.size() >= cap) return 0;
    std::memcpy(out, t.c_str(), t.size() + 1);
    return (int)t.size();
}

namespace jrd {

bool list_enabled() { return setting_on(kKeyList); }

bool poll(uint64_t now, bool force)
{
    (void)g_registered;
    Poller& p = P();
    if (!list_enabled()) return false;
    bool changed = false;
    if (p.seq > 0) {   // our request is out: has ITS answer come? (the toolkit keeps only the answer of its current request, by number)
        int len = 0, start = 0, ms = -1;
        const int done = ps3_np_matching2_room_list(p.buf.data(), (int)p.buf.size(), &len, &start, &ms);
        if (done == p.seq) {
            p.seq = 0; changed = true;
            jor::WirePage page;
            if (len > 0 && jor::parse_room_list(p.buf.data(), (size_t)len, &page)) { p.list.apply(page, start, now); p.rtt.add(ms); }
            else p.list.failed(len == -2 ? "the room list is too big" : len > 0 ? "the server's room list could not be read" : "no room list from the server");
        }
    }
    if (fight_on(p, now)) return changed;
    jor::Context c; c.own_build = jsp_net_build_word(); c.max_players_setting = max_players_setting();
    p.list.set_context(c);
    const bool was_in_flight = p.list.in_flight();
    const bool due = p.list.query_due(now, force);
    if (was_in_flight && !p.list.in_flight()) { p.seq = 0; changed = true; }   // the model gave a lost answer up: a late one is never taken
    if (due) {
        const int seq = ps3_np_matching2_list_rooms(p.list.next_start(), jor::RoomList::kPageMax);
        if (seq > 0) { p.list.requested(now); p.seq = seq; changed = true; }
    }
    return changed;
}
const jor::RoomList& list() { return P().list; }
int my_rtt_ms() { return P().rtt.best(); }

}  // namespace jrd
