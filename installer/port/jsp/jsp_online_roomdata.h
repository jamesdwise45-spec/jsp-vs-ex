// jsp_online_roomdata.h -- ENHANCEMENT (online menus, layout B data): the glue between toolkit patch 7943 and the room list model
// (jsp_online_rooms.h). jsp_online_roomdata.cpp; host test installer/tools/online_roomdata_test.cpp (with the toolkit and game calls faked).
//
// Two things, each with its own off switch (a play_settings.txt line or an environment variable):
//   JSP_ROOM_ADVERT (on unless 0): the rooms this game creates carry the room tag "jsr=1;ver=<build>;mode=<1v1|2v2>;rb=<0|1>[;name=...]"
//     (toolkit: one extra bin attribute 0x4A53, last; the title never sees it). JSP_ROOM_MODE = 1v1 or 2v2 (default 2v2: the game's rooms have
//     4 places), JSP_ROOM_NAME = a room name (optional; at most 24 printable characters; a name holding an address-like 1.2.3.4 is dropped).
//     rb=1 while native-room rollback is on (JSP_ROLLBACK=1 lobby start); ver is the rollback build word (mods folded in). Nothing else.
//   JSP_ROOM_LIST (on unless 0): the Rooms page's own SEARCH_ROOMS over the game's psnr connection, only while a page that shows rooms calls
//     poll() (nothing does yet), never while a fight runs (the fight HUD drew in the last 2 s, a rollback match runs, or the KO tracker is on),
//     paced by jor::RoomList (2 s minimum, 5 s auto refresh, a lost answer given up after 10 s) and by the toolkit (2 s, one in flight).
//     The ping it shows is this game's own round trip to the server (the request's send-to-reply time, the best of the last 8), with "~".
#ifndef JSP_ONLINE_ROOMDATA_H
#define JSP_ONLINE_ROOMDATA_H

#include "jsp_online_rooms.h"
#include <cstdint>
#include <string>

namespace jrd {

constexpr const char* kKeyList = "JSP_ROOM_LIST";
constexpr const char* kKeyAdvert = "JSP_ROOM_ADVERT";
constexpr const char* kKeyMode = "JSP_ROOM_MODE";
constexpr const char* kKeyName = "JSP_ROOM_NAME";
constexpr uint64_t kFightQuietMs = 2000;   // the fight HUD drew this recently: a fight is on screen
// on unless "0" (unset, empty or anything else: on)
inline bool switch_on(const char* v) { return !(v && v[0] == '0' && !v[1]); }
// The tag for these settings (pure): "" when off. mode: "1v1" or "2v2" (anything else, 3v3 included: 2v2).
inline std::string advert_text(bool on, uint32_t build, const std::string& mode, bool rollback, const std::string& name)
{
    if (!on) return std::string();
    jor::Advert a; a.build = build; a.mode = mode == "1v1" ? jor::Mode::M1v1 : jor::Mode::M2v2; a.rollback = rollback; a.name = name;
    return jor::make_advert(a);
}

// Main thread, every frame while a page that shows rooms is open. Reads a new answer, then sends the next request when one is due.
// force: the Refresh button (still never closer than 2 s). Returns true when the list or its state changed.
bool poll(uint64_t now_ms, bool force = false);
const jor::RoomList& list();
int my_rtt_ms();   // this game's round trip to the server, -1 unknown
bool list_enabled();

}  // namespace jrd

// The toolkit's tag provider (ps3_np_matching2_set_advert_fn), registered at start: the tag's length, 0 = no tag. Any thread; no lock of the toolkit held.
extern "C" int jsp_room_advert(char* out, int cap);

#endif
