// jsp_online_roomdata.h -- ENHANCEMENT (online menus, layout B data): the glue between toolkit patch 7943 and the room list model
// (jsp_online_rooms.h). jsp_online_roomdata.cpp; host test installer/tools/online_roomdata_test.cpp (with the toolkit and game calls faked).
//
// Two things, each with its own off switch (a play_settings.txt line or an environment variable):
//   JSP_ROOM_ADVERT (OFF unless 1, for now): the rooms this game creates carry the room tag
//     "jsr=1;ver=<build>;mode=<1v1|2v2>;rb=<0|1>;host=<online name>[;name=...]" (toolkit: one extra bin attribute 0x4A53, last; the title never
//     sees it). Off by default until the lead's two-copy check against the public server passes; the fork turns it on after that check.
//     JSP_ROOM_MODE = 1v1 or 2v2 (default 2v2: the game's rooms have 4 places), JSP_ROOM_NAME = a room name (optional; at most 24 printable
//     characters; a name that could hold an address is dropped, jor::looks_like_address). rb=1 while native-room rollback is on (JSP_ROLLBACK=1
//     lobby start); ver is the rollback build word (mods folded in); host is this player's online name (np_psnr_online_id, the owner name the
//     server lists: a tag is believed only while its host owns the room). Nothing else.
//   JSP_ROOM_LIST (on unless 0): the Rooms page's own SEARCH_ROOMS over the game's psnr connection, only while a page that shows rooms calls
//     poll() (nothing does yet), never while a fight runs (the fight HUD drew in the last 2 s, a rollback match runs, or the KO tracker is on;
//     the first call waits 2 s, as it cannot tell yet), each request numbered so a late answer is never taken for a newer one,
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
// on unless "0" (unset, empty or anything else: on): JSP_ROOM_LIST. JSP_ROOM_ADVERT is on only when "1" (for now).
inline bool switch_on(const char* v) { return !(v && v[0] == '0' && !v[1]); }
// The tag for these settings (pure): "" when off or without a valid host name. mode: "1v1" or "2v2" (anything else, 3v3 included: 2v2).
inline std::string advert_text(bool on, uint32_t build, const std::string& mode, bool rollback, const std::string& host, const std::string& name)
{
    if (!on) return std::string();
    jor::Advert a; a.build = build; a.mode = mode == "1v1" ? jor::Mode::M1v1 : jor::Mode::M2v2; a.rollback = rollback; a.host = host; a.name = name;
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
