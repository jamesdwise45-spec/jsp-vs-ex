// jsp_online_menu_flow.h -- ENHANCEMENT (online menus, layout B; JSP_ONLINE_MENU_B=1, off by default): the screens, the controller flow of
// DESIGN-R3.md section 4, the hand-off decisions to the game's own online screens, and the view (plain text and numbers) the painter draws.
// Pure: no Windows, no game memory, no drawing, no sockets. The glue (jsp_online_menu.cpp) feeds it pad edges and a Snap of the data every
// frame and carries out its Actions. Host-tested by installer/tools/online_menu_test.cpp.
//
// Screens and their controller table (spec section 4):
//   Hub, Play      focus Quick Play (or the last tile used); L1/R1 tabs (wrap, disabled skipped); d-pad 2x2 tiles, Right from the right
//                  column into Recent (when shown), Up from the top row into the tab row; Cross opens the tile; Circle leaves Online Battle;
//                  Triangle: the Discord invite hint.
//   Hub, Rooms     focus the first room (Create a Room when there is none); Up/Down rooms, Left to the Create / All rooms tiles; Cross join;
//                  Circle leave; Square create; Triangle refresh.
//   Rooms page     focus the room last joined, else the first; L1/R1 filters (3 vs 3 disabled: skipped); Up/Down rooms (wraps); Cross join;
//                  Circle back to the hub's Rooms tab; Square create; Triangle refresh.
//   Settings       the first row of the tab; L1/R1 tabs; Up/Down rows, Left/Right values; Cross edit / run; Circle back (saved when you leave);
//                  Square restores this tab's defaults (asks first).
//   Loading        Cancel; Circle cancels (back to the tile it came from).   Error: Try again (default) / Online Settings, Left/Right, Circle closes.
// Watch and the 3 vs 3 filter are shown disabled ("3 vs 3 online is coming later"). Nothing loops on screen except the busy icon.
//
// Hand-offs (Go): the hub never plays a match itself. Quick Play joins the room jor::RoomList::quick_pick chooses (a tag of this build: rollback
// for sure), through the runtime's join target (the Discord Join path); with open rooms listed but none tagged for this build it hands off to the
// game's own Search for a Room after kQuickFallbackMs (FIX, test14); with no open room it waits up to kQuickWaitMs and then offers Create a Room;
// with the port's room list off (JSP_ROOM_LIST=0) it hands off to the game's own Search for a Room. Ranked Match, Create a Room and Search for a
// Room hand off to the game's own screens. A room from the list or a code is joined through the join target. Direct Connection opens the
// Netcode tab of Online Settings (the existing direct-IP rollback keys, applied at the next start).
#ifndef JSP_ONLINE_MENU_FLOW_H
#define JSP_ONLINE_MENU_FLOW_H

#include "jsp_online_menu_settings.h"
#include "jsp_online_rooms.h"
#include "jsp_online_code.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace jomb {

// pad bits ((DIGITAL2 << 8) | DIGITAL1, as jpm)
enum : uint16_t { B_START = 0x0008, B_UP = 0x0010, B_RIGHT = 0x0020, B_DOWN = 0x0040, B_LEFT = 0x0080, B_L1 = 0x0400, B_R1 = 0x0800,
                  B_TRIANGLE = 0x1000, B_CIRCLE = 0x2000, B_CROSS = 0x4000, B_SQUARE = 0x8000 };
// The left stick as d-pad bits: out of a 64-step dead zone round the centre (0x80), with 16 steps of hysteresis against the last state.
inline uint16_t stick_buttons(int lx, int ly, uint16_t last)
{
    uint16_t b = 0;
    auto dir = [&](int v, uint16_t neg, uint16_t pos) {
        const int d = v - 128;
        const int in_neg = (last & neg) ? 48 : 64, in_pos = (last & pos) ? 48 : 64;
        if (d <= -in_neg) b |= neg; else if (d >= in_pos) b |= pos;
    };
    dir(lx, B_LEFT, B_RIGHT); dir(ly, B_UP, B_DOWN);
    return b;
}

enum Screen { S_HUB = 0, S_ROOMS = 1, S_SETTINGS = 2, S_CODE = 3 };
enum HubTab { HT_PLAY = 0, HT_ROOMS = 1, HT_WATCH = 2, HT_SETTINGS = 3, kHubTabs = 4 };
inline const char* hub_tab_text(int t) { return t == HT_PLAY ? "Play" : t == HT_ROOMS ? "Rooms" : t == HT_WATCH ? "Watch" : "Settings"; }
inline bool hub_tab_enabled(int t) { return t != HT_WATCH; }
enum Zone { Z_MAIN = 0, Z_SIDE = 1, Z_TABS = 2 };   // Play: tiles / Recent / tab row. Rooms tab: list / tiles / tab row.
enum Tile { T_QUICK = 0, T_RANKED = 1, T_CODE = 2, T_DIRECT = 3 };
enum Dialog { D_NONE = 0, D_LOADING, D_ERROR, D_NOROOM, D_UNSAVED, D_RESTORE };
enum class Go { None, Leave, Ranked, Create, Search, JoinRoom, Refresh, Test, BackToPortMenu };
inline const char* go_text(Go g)
{
    switch (g) {
    case Go::Leave: return "leave"; case Go::Ranked: return "ranked"; case Go::Create: return "create"; case Go::Search: return "search";
    case Go::JoinRoom: return "join room"; case Go::Refresh: return "refresh"; case Go::Test: return "test"; case Go::BackToPortMenu: return "back to Port Settings";
    default: return "none";
    }
}
struct Action { Go go = Go::None; uint64_t room = 0; std::string why; int mode = 0; std::string hint; };   // mode: Create's room mode (1 / 2), 0 = not a Create
// FIX (test15 review 9): hint = a line for the player that the hand-off notice shows (a Recent row's "tell NAME"); "" = the plain notice

// The hand-off notice on the hub for kNoticeMs (kHintNoticeMs with a hint) before the game's menus are driven, and the band the screen shows
// while they are (jsp_online_menu.cpp draw_strip; FIX test15 review 1: it was only in the 1.2 s notice before).
inline constexpr uint64_t kHintNoticeMs = 2500;
inline constexpr const char* kDriveStripText = "Opening the game's menus for you. Please wait.";
inline constexpr const char* kDriveStripStop = "Circle: Stop";
inline std::string handoff_notice(const Action& a)
{
    if (!a.hint.empty()) return a.hint + " Circle stops it.";
    return a.go == Go::Ranked ? "Opening Rank Match for you. Please wait; Circle stops it."
         : a.go == Go::JoinRoom ? "Joining the room for you. Please wait; Circle stops it."
         : "Opening Friendly Match for you. Please wait; Circle stops it.";
}

// The time from t to now in ms, 0 when now is earlier: the clock values come from the pad thread and from older snaps (a quick_start at the
// pad's time, then update() with the snap of the last poll), so a plain unsigned difference would wrap round into "a very long time".
inline uint64_t ms_since(uint64_t now, uint64_t t) { return now > t ? now - t : 0; }
inline constexpr uint64_t kQuickWaitMs = 30000;   // Quick Play waits this long for a room before it offers Create a Room
inline constexpr uint64_t kQuickErrorMs = 1500;   // an error is believed only this long after the start (the start's own refresh must go out first)
inline constexpr uint64_t kQuickFallbackMs = 2500; // FIX (test14): rooms listed but none tagged for this build this long after the start: the game's own search
inline constexpr uint64_t kIdleLeaveMs = 180000;  // the hub closes after 180 s without input (JSP_ONLINE_MENU_IDLE_S; 0 = never)

struct RecentRow { std::string name, mode, when; };
// What the flow and the painter read, copied from the data each frame by the glue (or made by a test).
struct Snap {
    bool list_on = true;               // JSP_ROOM_LIST (the port's own room list request)
    jor::RoomList list;                // jrd::list()
    int rtt = -1;                      // jrd::my_rtt_ms(): this game's round trip to the server
    uint64_t now = 0;
    bool recent_on = false;            // JSP_ONLINE_RECENT=1 (opt-in)
    std::vector<RecentRow> recent;
    std::string server;                // repsn.ini server= (shown in Connection and the error)
    int offer_mode = 2;                // jsp_online_1v1_room_mode(): what this PC offers when it hosts (1 = 1 vs 1, 2 = 2 vs 2)
    bool one_ok = true;                // JSP_ONLINE_1V1 is not 0 (jsp_native_1v1_on): 1 vs 1 can be chosen
    bool rollback = true;              // the badge: this session can play rollback
    bool ranked_rb = false;            // ENHANCEMENT (test15): jsp_net_ranked_rollback(): Rank Match plays on rollback (the Rank Match tile)
    int discord_app = 1;               // jsp_discord_app_state(): 1 = JSP_DISCORD_APP_ID set, 2 = only the build's service, 0 = none
    std::string version;               // the legend's right-hand text
    std::string release;               // FIX (text review): this game's version as the main menu shows it (release.txt), "" when not known
};

// ---- the switch and the entry -------------------------------------------------------------------------------------------------------
// JSP_ONLINE_MENU_B (play_settings.txt or the environment): on only when exactly "1"; unset, empty or anything else = off (the game's own
// Online Battle menus, exactly as before).
inline bool menu_b_on(const char* v) { return v && v[0] == '1' && !v[1]; }
inline constexpr int kOnlineBattleRow = 4;   // the game's row of Online Battle (the Battle Modes page and the one-page menu alike)
// The hub opens instead of the game's Online Battle on a NEW Cross press while the main list is up (no submenu), on the Battle Modes page
// (or the one-page menu) and not sliding, with the cursor on Online Battle, and no hand-off script is driving the menus.
inline bool open_hub_now(bool on, bool main_list, bool page_ok, int row, bool cross_edge, bool nav_busy)
{
    return on && main_list && page_ok && row == kOnlineBattleRow && cross_edge && !nav_busy;
}
// The hand-off scripts (jsp_net_native.cpp's autopilot steps, run with the player's presses held back, a fresh Circle handing the pad back at once, and a 60 s limit). They start on
// the main list where the hub was opened (Online Battle highlighted) and end on the game's own screen: the Online Battle list is Rank Match,
// Friendly Match; Friendly Match is Create a Room, Search for a Room (k_host_script / k_join_script). JoinRoom is the Discord Join drive: the
// runtime's join target makes the search list that one room, and J presses Cross until it is joined.
inline const char* nav_script(Go g)
{
    switch (g) {
    case Go::Ranked: return "home battle row4 X~sub4@7000 w2500 X end";
    case Go::Create: return "home battle row4 X~sub4@7000 w2500 D w1000 X w3000 X end";
    case Go::Search: return "home battle row4 X~sub4@7000 w2500 D w1000 X w4000 D w1000 X end";
    case Go::JoinRoom: return "home battle row4 X~sub4@7000 w2500 D w1000 X w4000 D w1000 J end";
    default: return nullptr;
    }
}

// ---- the hand-off decisions (pure) -------------------------------------------------------------------------------------------------
enum class QP { Join, Wait, NoRoom, Error, GameSearch };
// FIX (test14 tester logs: Quick Play never found a room, 9 of 9 tries): quick_pick takes only rooms with this build's room tag (patch 7943), and
// the tag is off by default (JSP_ROOM_ADVERT), so no room ever qualified. Now: a tagged room of this build is still joined at once; when the list
// has open rooms but none qualifies (no tags, or other builds) for kQuickFallbackMs, Quick Play hands off to the game's own Search for a Room
// (the Search route): the game's own filters leave out the rooms it cannot join (in a fight, closed: the "not in this search" of b/cur:1866), the
// player sees the rooms and picks one, and the port never puts a player blind into an untagged room whose mode it cannot see (a 1 vs 1 room shows
// 4 places: a third human would land in it) or of another build. No open room at all: wait as before, then the no-room dialog (Create a Room).
// FIX (test15 review 5): only a room with a free place counts (members < max; a tagged 1 vs 1 room is full with 2): a list of full rooms
// waits, then offers Create a Room, instead of sending the player to a search that finds nothing.
inline bool room_open(const jor::RoomEntry& r) { return r.has_place(); }   // the same rule as quick_pick (jsp_online_rooms.h)
inline bool has_open_room(const std::vector<jor::RoomEntry>& v) { for (const jor::RoomEntry& r : v) if (room_open(r)) return true; return false; }
inline QP quick_play(const Snap& s, uint64_t since, uint64_t now, jor::RoomEntry* pick)
{
    if (!s.list_on) return QP::GameSearch;   // no port list: the game's own Search for a Room
    if (s.list.quick_pick(jor::Tab::All, pick)) return QP::Join;
    if (!s.list.has_data() && !s.list.error().empty() && !s.list.in_flight() && ms_since(now, since) >= kQuickErrorMs) return QP::Error;
    if (s.list.has_data() && has_open_room(s.list.rooms(jor::Tab::All)) && ms_since(now, since) >= kQuickFallbackMs) return QP::GameSearch;
    if (ms_since(now, since) >= kQuickWaitMs) return QP::NoRoom;
    return QP::Wait;
}
inline constexpr uint64_t kCodeCheckMs = 12000;   // Join with Code waits this long for the server's answer about an unlisted room
// Join with Code: the decision for a typed code (room = the room to join on Go::JoinRoom); why = the player-facing line otherwise.
// listed_only: the list is the server's answer asked for after the code was typed: a room that is not in it is not joined (Go::None);
// otherwise a room missing from the list gives Go::Refresh (ask the server first).
inline Go code_decision(const std::string& typed, const std::string& server, const jor::RoomList& list, uint64_t* room, std::string* why,
                        bool listed_only = false)
{
    const jocode::Decoded d = jocode::decode(typed, server);
    if (d.kind != jocode::Kind::Room) {
        *why = d.kind == jocode::Kind::ServerInvite ? "That's a server invite code. This version can't use those yet." : jocode::kind_text(d.kind);
        return Go::None;
    }
    bool listed = false;
    for (const jor::RoomEntry& e : list.rooms(jor::Tab::All)) {
        if (e.id != d.room) continue;
        if (!jocode::host_matches(d, e.host)) { *why = "That code is out of date. Ask for a new one."; return Go::None; }
        listed = true;
    }
    *room = d.room;
    if (listed) return Go::JoinRoom;
    if (listed_only) { *why = "That room is not open on the server now (closed or full). Ask for a new code."; return Go::None; }
    return Go::Refresh;
}

// ---- the view ------------------------------------------------------------------------------------------------------------------------
enum Glyph { G_CROSS = 0, G_CIRCLE, G_SQUARE, G_TRIANGLE };
struct TabV { std::string label; int state = TAB_INACTIVE; };
struct LegendV { int glyph = G_CROSS; std::string word; };
struct ChipV { std::string text; int kind = 0; };   // 0 gold, 1 dark, 2 off (grey)
struct TileV { std::string name, sub; std::vector<ChipV> chips; int hero = 0; float box[4] = { 0, 0, 1, 1 }; bool off = false; };   // off: shown greyed ("Coming later")
struct RecentV { std::string name, line, chip; bool won = false; int icon = 0; };
struct RoomV { std::string name, host, mode, netcode, version; int n = 0, max = 0, ms = -1, rb = 0; };
struct RowV { std::string label, value; bool cycles = false, sep = false, off = false; };   // off: greyed, cannot change (FIX test15 review 6)
struct OptV { std::string name, text; bool on = false; };
struct DialogV { int kind = D_NONE; std::string title, line1, line2, small, timer; std::vector<std::string> buttons; int focus = 0; };
struct PageView {
    int screen = S_HUB, w = 1920, h = 1080;
    std::string title, badge, status, help; bool help_err = false;
    std::vector<TabV> tabs;
    std::vector<LegendV> legend; std::string version;
    // hub, Play
    std::vector<TileV> tiles; int tile_focus = -1;
    bool recent_on = false; std::vector<RecentV> recent; int recent_focus = -1;
    // hub Rooms tab and the Rooms page
    std::vector<RoomV> rooms; int room_sel = -1; int side_focus = -1, empty_focus = -1; std::string create_sub;   // what Create makes (offer_mode)
    std::string rooms_note, rooms_foot, state_title, state_line1, state_line2;
    RoomV detail; bool has_detail = false;
    // Online Settings
    std::vector<RowV> rows; int row_sel = -1; bool picking = false; int pick_pos = 0;
    std::string det_head; std::vector<std::string> det_text; std::vector<std::pair<std::string, std::string>> det_facts; std::vector<OptV> det_opts;
    int det_ms = -2; std::string det_rest;   // STATUS when connected (r3: bars, "Connected", the figure, the rest); -2 = the plain line
    // Join with Code
    std::string code; int code_pos = 0;
    DialogV dlg;
    std::string key() const;   // everything drawn, as one string: a repaint is skipped when it is the same
};

// ---- the flow ------------------------------------------------------------------------------------------------------------------------
class Flow {
public:
    jpm::Backend* be = nullptr; jpm::SettingsIO* io = nullptr;   // the settings page's backend (null: read only)
    uint64_t idle_ms = kIdleLeaveMs;
    bool open = false;
    int screen = S_HUB, hub_tab = HT_PLAY, zone = Z_MAIN, tab_focus = HT_PLAY;
    int tile = T_QUICK, recent_sel = 0;              // Play
    int room_sel = 0, side = 0;                      // hub Rooms tab: list row / tile (0 Create, 1 All rooms)
    int filter = 0, page_sel = 0, page_top = 0, empty_btn = 0;   // Rooms page
    int create_mode = 2;                             // the room mode Create makes (the 1 VS 1 / 2 VS 2 chips; Left / Right on Create)
    uint64_t last_joined = 0;
    bool from_port_menu = false;                     // the settings page was opened from Port Settings > Online
    int settings_back_tab = HT_PLAY;
    Settings set;
    std::string code; int code_pos = 0; uint64_t code_check = 0;   // code_check: when the server was asked about the typed code (0 = not asking)
    int dlg = D_NONE, dlg_btn = 0; uint64_t dlg_since = 0; int dlg_from_tile = T_QUICK; std::string dlg_why;
    std::string msg; bool msg_err = false;
    uint16_t prev = 0;
    uint64_t last_input = 0;
    bool code_on = false;   // FIX (text review): Join with Code opens its page (off: greyed "Coming later" until a room code is shown somewhere)
    Snap snap;
    std::vector<Action> out;
    std::vector<std::string> events;

    // Online Battle was chosen: the hub opens on Play, focus on the last tile used.
    void open_hub(uint64_t now)
    {
        open = true; screen = S_HUB; hub_tab = HT_PLAY; zone = Z_MAIN; tab_focus = HT_PLAY; dlg = D_NONE; msg.clear(); msg_err = false;
        create_mode = snap.one_ok && snap.offer_mode == 1 ? 1 : 2;   // what this PC offers now (JSP_ONLINE_MODE)
        from_port_menu = false; last_input = now; prev = 0xFFFF;   // a button still held from the press that opened the hub is no press here
        events.push_back("hub open (Play, tile " + std::to_string(tile) + ")");
    }
    // Port Settings > Online: the settings page alone; Circle saves and goes back to Port Settings.
    void open_settings_only(uint64_t now)
    {
        open = true; dlg = D_NONE; msg.clear(); last_input = now; prev = 0xFFFF;
        enter_settings(ST_CONNECTION); from_port_menu = true;
    }
    void close(const char* why) { open = false; dlg = D_NONE; code_check = 0; events.push_back(std::string("closed (") + why + ")"); }

    // One composed pad report (buttons with the stick already folded in).
    void feed(uint16_t raw, uint64_t now)
    {
        if (!open) return;
        const uint16_t edge = uint16_t(raw & ~prev);
        prev = raw;
        if (raw) last_input = now;
        if (!edge) return;
        if (dlg != D_NONE) { feed_dialog(edge, now); return; }
        if (screen == S_HUB) feed_hub(edge, now);
        else if (screen == S_ROOMS) feed_rooms(edge);
        else if (screen == S_SETTINGS) feed_settings(edge);
        else feed_code(edge, now);
    }
    // Every frame (the data and the clock): Quick Play's wait, the idle leave.
    void update(const Snap& s)
    {
        snap = s;
        if (!open) return;
        const uint64_t now = s.now;
        if (dlg == D_LOADING) {
            jor::RoomEntry pick;
            const QP q = quick_play(snap, dlg_since, now, &pick);
            if (q == QP::Join) { dlg = D_NONE; join(pick.id, "Quick Play: " + pick.host + "'s room"); }
            else if (q == QP::GameSearch) {
                dlg = D_NONE;
                go(Go::Search, snap.list_on ? "Quick Play: no room tagged for this build: the game's own Search for a Room"
                                            : "Quick Play without the port's room list: the game's own Search for a Room");
            }
            else if (q == QP::Error) { dlg = D_ERROR; dlg_btn = 0; dlg_why = snap.list.error(); events.push_back("quick play: error: " + dlg_why); }
            else if (q == QP::NoRoom) { dlg = D_NOROOM; dlg_btn = 0; events.push_back("quick play: no room in 30 s"); }
            return;
        }
        if (code_check && screen == S_CODE) code_tick(now);
        // Quick Play's wait has its own 30 s; an open text picker (a server, a name, an address being typed) is never cut off
        if (idle_ms && dlg != D_LOADING && !(screen == S_SETTINGS && set.editing()) && ms_since(now, last_input) >= idle_ms) idle_leave(now);
    }
    std::vector<Action> take() { std::vector<Action> a; a.swap(out); return a; }
    // FIX (text review): the glue's hand-off notice on the help band (the page stays up for it), and its end
    void notice(const std::string& m) { say(m); }

    // the hub's tab row: L1 / R1 (dir -1 / +1), wrapping, the disabled tabs skipped
    static int next_tab(int t, int dir, int n, bool (*enabled)(int))
    {
        for (int k = 0; k < n; k++) { t = ((t + dir) % n + n) % n; if (enabled(t)) return t; }
        return t;
    }
    static bool filter_enabled(int t) { return jor::tab_enabled(jor::Tab(t)); }
    static bool set_tab_enabled(int) { return true; }

    std::vector<jor::RoomEntry> page_rooms() const { return snap.list.rooms(jor::Tab(filter)); }
    std::vector<jor::RoomEntry> hub_rooms() const { std::vector<jor::RoomEntry> v = snap.list.rooms(jor::Tab::All); if (v.size() > size_t(kHubRoomRows)) v.resize(size_t(kHubRoomRows)); return v; }
    bool recent_shown() const { return snap.recent_on && !snap.recent.empty(); }

    PageView view(int w, int h) const;

private:
    void go(Go g, const std::string& why, uint64_t room = 0)
    {
        out.push_back(Action{ g, room, why, g == Go::Create ? create_mode : 0, std::string() });
        events.push_back(std::string("hand-off: ") + go_text(g) + (room ? " " + std::to_string((unsigned long long)room) : std::string()) + " (" + why + ")");
    }
    void join(uint64_t room, const std::string& why) { last_joined = room; go(Go::JoinRoom, why, room); }
    void say(const std::string& m, bool err = false) { msg = m; msg_err = err; }
    // the Create chips: 1 vs 1 <-> 2 vs 2 (1 vs 1 greyed with JSP_ONLINE_1V1=0)
    void switch_mode()
    {
        if (!snap.one_ok) { create_mode = 2; say(kOneOffText); return; }
        create_mode = create_mode == 1 ? 2 : 1;
        say(create_mode == 1 ? kOneNewText : "2 vs 2: up to four players, CPU fill.");
        events.push_back(std::string("create: room mode ") + (create_mode == 1 ? "1 vs 1" : "2 vs 2"));
    }
    // 180 s without input on any screen or dialog (not Quick Play's wait, not an open text picker): the page closes. Settings are saved as
    // on Circle; a change that fails the save check is never dropped: the page stays, with the not-saved dialog up.
    void idle_leave(uint64_t now)
    {
        const std::string why = "idle " + std::to_string(idle_ms / 1000) + " s";
        last_input = now;
        const bool in_settings = screen == S_SETTINGS || dlg == D_UNSAVED || dlg == D_RESTORE;
        dlg = D_NONE; code_check = 0;
        if (in_settings) {
            const Settings::Leave L = set.leave();
            pull_settings();
            if (!L.ok) {
                screen = S_SETTINGS; dlg = D_UNSAVED; dlg_btn = 0; dlg_why = L.msg;
                events.push_back("idle: the settings could not be saved (" + L.msg + "): the page stays open with them");
                return;
            }
            go(from_port_menu ? Go::BackToPortMenu : Go::Leave, why);
            return;
        }
        go(Go::Leave, why);
    }
    // the server's answer about a typed code that was not in the list
    void code_tick(uint64_t now)
    {
        const jor::RoomList& L = snap.list;
        const bool fresh = L.has_data() && ms_since(now, L.age_ms(now)) >= code_check;
        if (fresh) {
            code_check = 0;
            uint64_t room = 0; std::string why;
            if (code_decision(code, snap.server, L, &room, &why, true) == Go::JoinRoom) join(room, "Join with Code " + jocode::pretty(code) + " (checked with the server)");
            else say(why, true);
        } else if ((!L.error().empty() && !L.in_flight() && ms_since(now, code_check) >= kQuickErrorMs) || ms_since(now, code_check) >= kCodeCheckMs) {
            code_check = 0;
            say("The server did not answer about that room. Try again.", true);
        }
    }

    void switch_hub_tab(int t)
    {
        if (t == HT_SETTINGS) { settings_back_tab = hub_tab; enter_settings(ST_CONNECTION); return; }
        hub_tab = t; tab_focus = t; msg.clear();
        if (t == HT_ROOMS) { zone = hub_rooms().empty() ? Z_SIDE : Z_MAIN; side = 0; room_sel = 0; }
        else zone = Z_MAIN;
        events.push_back(std::string("hub tab ") + hub_tab_text(t));
    }
    void enter_settings(int t)
    {
        screen = S_SETTINGS; from_port_menu = false; msg.clear();
        set.one_ok = snap.one_ok;
        set.discord_app = snap.discord_app;
        set.enter(be, io, t);
        for (auto& e : set.events) events.push_back(e);
        set.events.clear();
    }
    void leave_settings()
    {
        screen = S_HUB; msg.clear();
        { const int i = extra_index(SR_MODE); if (set.loaded && i >= 0) create_mode = set.one_ok && set.ex0[i] ? 1 : 2; }   // the saved Room mode
        if (from_port_menu) { go(Go::BackToPortMenu, "settings closed"); return; }
        switch_hub_tab(settings_back_tab == HT_SETTINGS ? HT_PLAY : settings_back_tab);
        if (!set.msg.empty()) say(set.msg, set.msg_err);
    }
    void quick_start(uint64_t now)
    {
        dlg = D_LOADING; dlg_btn = 0; dlg_since = now; dlg_from_tile = T_QUICK;
        events.push_back("quick play: finding a room");
        go(Go::Refresh, "quick play");
        update(snap);   // a pick already in the list goes at once
    }
    void open_tile(int t, uint64_t now)
    {
        tile = t;
        if (t == T_QUICK) quick_start(now);
        else if (t == T_RANKED) go(Go::Ranked, "the game's own Rank Match");
        else if (t == T_CODE && !code_on) say(kCodeLaterText);   // FIX (text review): no screen shows a room code yet, so nobody has one to type
        else if (t == T_CODE) { screen = S_CODE; code.clear(); code_pos = 0; code_check = 0; msg.clear(); events.push_back("join with code"); }
        else { settings_back_tab = HT_PLAY; enter_settings(ST_NETCODE); say("Set Netcode to Rollback by IP, then enter the host's address. Restart the game to apply."); }
    }

    void feed_hub(uint16_t e, uint64_t now)
    {
        if (e & (B_L1 | B_R1)) { switch_hub_tab(next_tab(hub_tab, (e & B_L1) ? -1 : 1, kHubTabs, hub_tab_enabled)); return; }
        if (e & B_CIRCLE) { go(Go::Leave, "Circle on the hub"); return; }
        if (zone == Z_TABS) {
            if (e & (B_LEFT | B_RIGHT)) tab_focus = next_tab(tab_focus, (e & B_LEFT) ? -1 : 1, kHubTabs, hub_tab_enabled);
            if (e & B_DOWN) zone = hub_tab == HT_ROOMS && hub_rooms().empty() ? Z_SIDE : Z_MAIN;
            if (e & B_CROSS) { if (tab_focus != hub_tab) switch_hub_tab(tab_focus); else zone = Z_MAIN; }
            return;
        }
        if (hub_tab == HT_PLAY) {
            if (e & B_TRIANGLE) { say("Friends can join from your Discord profile while you're in a room."); return; }
            if (zone == Z_SIDE) {   // Recent opponents
                const int n = int(snap.recent.size());
                if (n == 0) { zone = Z_MAIN; return; }
                if (e & B_UP) { if (recent_sel > 0) recent_sel--; }
                if (e & B_DOWN) { if (recent_sel < std::min(n, kRecentRows) - 1) recent_sel++; }
                if (e & B_LEFT) { zone = Z_MAIN; tile = recent_sel < 2 ? T_RANKED : T_DIRECT; }
                if (e & (B_SQUARE | B_CROSS)) {
                    const std::string nm = snap.recent[size_t(std::min(recent_sel, n - 1))].name;
                    go(Go::Create, "invite " + nm + ": a room of your own");
                    out.back().hint = "Tell " + nm + " to pick your room in Rooms.";   // FIX (test15 review 9): the notice shows it
                    say(out.back().hint);
                }
                return;
            }
            const int r = tile / 2, c = tile % 2;
            if (e & B_UP) { if (r == 0) { zone = Z_TABS; tab_focus = hub_tab; } else tile -= 2; }
            if (e & B_DOWN) { if (r == 0) tile += 2; }
            if (e & B_LEFT) { if (c == 1) tile -= 1; }
            if (e & B_RIGHT) { if (c == 0) tile += 1; else if (recent_shown()) { zone = Z_SIDE; recent_sel = std::min(recent_sel, int(snap.recent.size()) - 1); } }
            if (e & B_CROSS) open_tile(tile, now);
            return;
        }
        // the Rooms tab
        const std::vector<jor::RoomEntry> rooms = hub_rooms();
        if (e & B_SQUARE) { go(Go::Create, "Square on the Rooms tab"); return; }
        if (e & B_TRIANGLE) { go(Go::Refresh, "Triangle on the Rooms tab"); say("Refreshing the room list..."); return; }
        if (zone == Z_SIDE || rooms.empty()) {
            zone = Z_SIDE;
            if (e & B_UP) { if (side == 0) { zone = Z_TABS; tab_focus = hub_tab; } else side = 0; }
            if (e & B_DOWN) side = 1;
            if (side == 0 && (e & (B_LEFT | B_RIGHT))) { switch_mode(); return; }   // Create: Left / Right picks 1 vs 1 or 2 vs 2
            if ((e & B_RIGHT) && !rooms.empty()) zone = Z_MAIN;
            if (e & B_CROSS) { if (side == 0) go(Go::Create, "Create a Room tile"); else open_rooms_page(); }
            return;
        }
        const int n = int(rooms.size());
        room_sel = std::min(room_sel, n - 1);
        if (e & B_UP) { if (room_sel == 0) { zone = Z_TABS; tab_focus = hub_tab; } else room_sel--; }
        if (e & B_DOWN) { if (room_sel < n - 1) room_sel++; }
        if (e & B_LEFT) { zone = Z_SIDE; side = room_sel < 2 ? 0 : 1; }
        if (e & B_CROSS) join(rooms[size_t(room_sel)].id, "Rooms tab: " + rooms[size_t(room_sel)].host + "'s room");
    }
    void open_rooms_page()
    {
        screen = S_ROOMS; filter = 0; msg.clear(); empty_btn = 0;
        const std::vector<jor::RoomEntry> v = page_rooms();
        page_sel = 0;
        for (size_t i = 0; i < v.size(); i++) if (v[i].id == last_joined) page_sel = int(i);
        page_top = scroll_top(0, page_sel, int(v.size()), kPageRows);
        events.push_back("rooms page");
        go(Go::Refresh, "rooms page open");
    }
    void feed_rooms(uint16_t e)
    {
        if (e & (B_L1 | B_R1)) {
            filter = next_tab(filter, (e & B_L1) ? -1 : 1, jor::kTabs, filter_enabled);
            page_sel = 0; page_top = 0; empty_btn = 0; msg.clear();
            events.push_back(std::string("rooms filter ") + jor::tab_text(jor::Tab(filter)));
            return;
        }
        if (e & B_CIRCLE) { screen = S_HUB; switch_hub_tab(HT_ROOMS); zone = Z_SIDE; side = 1; return; }
        if (e & B_SQUARE) { go(Go::Create, "Square on the Rooms page"); return; }
        if (e & B_TRIANGLE) { go(Go::Refresh, "Triangle on the Rooms page"); say("Refreshing the room list..."); return; }
        const std::vector<jor::RoomEntry> v = page_rooms();
        const int n = int(v.size());
        if (n == 0) {   // the empty state: Create a Room (default) / Search again
            if (e & (B_UP | B_DOWN)) empty_btn ^= 1;
            if (e & B_CROSS) { if (empty_btn == 0) go(Go::Create, "Create a Room (no rooms)"); else { go(Go::Refresh, "Search again"); say("Searching again..."); } }
            return;
        }
        page_sel = std::min(page_sel, n - 1);
        if (e & B_DOWN) page_sel = (page_sel + 1) % n;
        if (e & B_UP) page_sel = (page_sel + n - 1) % n;
        page_top = scroll_top(page_top, page_sel, n, kPageRows);
        if (e & B_CROSS) join(v[size_t(page_sel)].id, "Rooms page: " + v[size_t(page_sel)].host + "'s room");
    }
    void feed_settings(uint16_t e)
    {
        if (set.editing()) { set.feed(e); pull_settings(); return; }
        if (e & (B_L1 | B_R1)) { set.set_tab(next_tab(set.tab, (e & B_L1) ? -1 : 1, kSetTabs, set_tab_enabled)); msg.clear(); return; }
        if (e & B_SQUARE) { if (set.tab != ST_ABOUT && set.loaded) { dlg = D_RESTORE; dlg_btn = 1; } return; }
        if (e & B_CIRCLE) {
            const Settings::Leave L = set.leave();
            pull_settings();
            if (L.ok) { if (L.wrote) set.msg = L.msg; set.msg_err = false; leave_settings(); }
            else { dlg = D_UNSAVED; dlg_btn = 0; dlg_why = L.msg; }
            return;
        }
        const Settings::Result r = set.feed(e);
        pull_settings();
        if (r == Settings::TEST) { go(Go::Test, "Test connection"); say("Asking the server for its room list..."); }
        else if (r == Settings::ASK_RESTORE) { dlg = D_RESTORE; dlg_btn = 1; }
    }
    void pull_settings() { for (auto& x : set.events) events.push_back(x); set.events.clear(); }
    void feed_code(uint16_t e, uint64_t now)
    {
        const char* a = jocode::kAlphabet;
        const int n = int(std::strlen(a));
        if (e & B_CIRCLE) { screen = S_HUB; hub_tab = HT_PLAY; zone = Z_MAIN; tile = T_CODE; msg.clear(); code_check = 0; return; }
        if (code_check) return;   // asking the server: the code stays as typed
        int step = (e & B_DOWN) ? 1 : (e & B_UP) ? -1 : 0;
        if (step) {
            if (code_pos >= int(code.size())) { if (int(code.size()) < jocode::kSymbols) code.push_back(a[step > 0 ? 0 : n - 1]); }
            else { const char* at = std::strchr(a, code[size_t(code_pos)]); const int i = at ? int(at - a) : 0; code[size_t(code_pos)] = a[((i + step) % n + n) % n]; }
            msg.clear();
        }
        if ((e & B_LEFT) && code_pos > 0) code_pos--;
        if ((e & B_RIGHT) && code_pos < int(code.size()) && code_pos + 1 < jocode::kSymbols) code_pos++;   // up to the empty slot after the last one
        if ((e & B_SQUARE) && !code.empty()) { if (code_pos >= int(code.size())) { code.pop_back(); code_pos = int(code.size()); } else code.erase(size_t(code_pos), 1); }
        if (e & B_CROSS) {
            uint64_t room = 0; std::string why;
            const Go g = code_decision(code, snap.server, snap.list, &room, &why);
            if (g == Go::JoinRoom) join(room, "Join with Code " + jocode::pretty(code));
            else if (g == Go::Refresh && !snap.list_on) join(room, "Join with Code " + jocode::pretty(code) + " (no room list: not checked)");
            else if (g == Go::Refresh) {   // not in the list: ask the server, then decide on its answer
                code_check = now ? now : 1;
                go(Go::Refresh, "Join with Code: checking the room");
                say("Asking the server about that room...");
                events.push_back("join with code: room not listed, asking the server");
            } else say(why.empty() ? std::string("Type the 9-character code.") : why, true);
        }
    }
    void feed_dialog(uint16_t e, uint64_t now)
    {
        const int nb = dlg == D_LOADING ? 1 : 2;
        if ((e & (B_LEFT | B_RIGHT)) && nb == 2) dlg_btn ^= 1;
        const bool cross = (e & B_CROSS) != 0, circle = (e & B_CIRCLE) != 0;
        if (!cross && !circle) return;
        const int d = dlg;
        dlg = D_NONE;
        switch (d) {
        case D_LOADING: tile = dlg_from_tile; events.push_back("quick play: cancelled"); break;
        case D_ERROR:
            if (cross && dlg_btn == 0) quick_start(now);
            else if (cross) { settings_back_tab = HT_PLAY; enter_settings(ST_CONNECTION); }
            else tile = dlg_from_tile;
            break;
        case D_NOROOM:
            if (cross && dlg_btn == 0) go(Go::Create, "Quick Play found no room");
            else if (cross) quick_start(now);
            else tile = dlg_from_tile;
            break;
        case D_UNSAVED:
            if (cross && dlg_btn == 1) { set.drop(); pull_settings(); set.msg.clear(); leave_settings(); }
            break;
        case D_RESTORE:
            if (cross && dlg_btn == 0) { set.restore(set.tab); pull_settings(); }
            break;
        default: break;
        }
    }
};

// ---- the view (built on the pad thread under the glue's lock; painted on its worker) --------------------------------------------------
inline std::string PageView::key() const
{
    std::string k;
    auto add = [&k](const std::string& s) { k += s; k += '\x1f'; };
    auto num = [&k](long long v) { k += std::to_string(v); k += ','; };
    num(screen); num(w); num(h); add(title); add(badge); add(status); add(help); num(help_err);
    for (const TabV& t : tabs) { add(t.label); num(t.state); }
    for (const LegendV& l : legend) { num(l.glyph); add(l.word); }
    add(version);
    for (const TileV& t : tiles) { add(t.name); add(t.sub); for (const ChipV& c : t.chips) { add(c.text); num(c.kind); } num(t.hero); }
    num(tile_focus); num(recent_on);
    for (const RecentV& r : recent) { add(r.name); add(r.line); add(r.chip); }
    num(recent_focus);
    for (const RoomV& r : rooms) { add(r.name); add(r.host); add(r.mode); num(r.n); num(r.max); num(r.ms); num(r.rb); }
    num(room_sel); num(side_focus); num(empty_focus); add(create_sub); add(rooms_note); add(rooms_foot); add(state_title); add(state_line1); add(state_line2);
    num(has_detail); add(detail.name); add(detail.host); add(detail.netcode); add(detail.version); num(detail.ms);
    for (const RowV& r : rows) { add(r.label); add(r.value); num(r.cycles); num(r.sep); num(r.off); }
    num(row_sel); num(picking); num(pick_pos); add(det_head);
    for (const std::string& s : det_text) add(s);
    for (const auto& f : det_facts) { add(f.first); add(f.second); }
    num(det_ms); add(det_rest);
    for (const OptV& o : det_opts) { add(o.name); num(o.on); }
    add(code); num(code_pos);
    num(dlg.kind); add(dlg.title); add(dlg.line1); add(dlg.line2); add(dlg.small); add(dlg.timer); num(dlg.focus);
    for (const std::string& b : dlg.buttons) add(b);
    return k;
}

// Names and room names in the menu fonts: both fonts (the game's system font and menu_font.jmf) hold printable ASCII only, so UTF-8 is
// folded to it: Latin-1 and Latin Extended-A letters lose their accents (Jose Nunez, Bjorn, Lodz), curly quotes and dashes become ' " -,
// an ellipsis "...", anything else (CJK, emoji) one '?'. The apostrophe is in both fonts and stays.
inline std::string fold_latin(const std::string& s)
{
    static const char* const l1 = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00C0..U+00FF
    static const char* const xa = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOo"
                                  "RrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";                         // U+0100..U+017F
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { o += c >= 0x20 && c < 0x7F ? char(c) : '?'; i++; continue; }
        int n = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        uint32_t cp = n == 3 ? c & 0x07u : n == 2 ? c & 0x0Fu : c & 0x1Fu;
        size_t j = i + 1;
        for (int k = 0; k < n && j < s.size() && ((unsigned char)s[j] & 0xC0) == 0x80; k++, j++) cp = (cp << 6) | ((unsigned char)s[j] & 0x3Fu);
        if (n == 0 || j - i != size_t(n) + 1) { o += '?'; i = j; continue; }   // a stray or cut sequence: one '?'
        i = j;
        if (cp >= 0xC0 && cp <= 0xFF) o += l1[cp - 0xC0];
        else if (cp >= 0x100 && cp <= 0x17F) o += xa[cp - 0x100];
        else if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) o += '\'';
        else if (cp == 0x201C || cp == 0x201D) o += '"';
        else if (cp >= 0x2010 && cp <= 0x2015) o += '-';
        else if (cp == 0x2026) o += "...";
        else if (cp == 0xA0 || cp == 0x3000) o += ' ';
        else o += '?';
    }
    return o;
}
// which of the game's four player icons a name shows (stable per name; the store keeps no icon)
inline int icon_of(const std::string& name) { uint32_t h = 2166136261u; for (unsigned char ch : name) h = (h ^ ch) * 16777619u; return int(h >> 7) & 3; }
inline std::string ms_text(int ms) { return ms < 0 ? std::string("--") : std::to_string(ms); }
// FIX (text review): "1 room" / "3 rooms"; an error text as a sentence ("no answer from the server" -> "No answer from the server.")
inline std::string rooms_text(int n) { return std::to_string(n < 0 ? 0 : n) + (n == 1 ? " room" : " rooms"); }
inline std::string sentence(std::string t)
{
    if (t.empty()) return t;
    if (t[0] >= 'a' && t[0] <= 'z') t[0] = char(t[0] - 'a' + 'A');
    if (t.back() != '.' && t.back() != '?' && t.back() != '!') t += '.';
    return t;
}
inline RoomV room_view(const jor::RoomEntry& e, int rtt)
{
    RoomV r;
    r.name = e.display_name() == "?" ? e.host + "'s room" : e.display_name();
    r.host = e.host; r.mode = e.mode == jor::Mode::Unknown ? std::string("--") : e.mode_label();   // FIX (text review): an untagged room shows no mode
    r.n = e.members; r.max = e.max; r.ms = rtt; r.rb = int(e.rb);
    r.netcode = e.netcode; r.version = e.version_text();
    return r;
}

// ENHANCEMENT (test15, Rank Match on rollback): the Rank Match tile says what it plays. With ranked rollback on (owner rule 2026-11-28) it carries the
// ROLLBACK chip; off, it says it uses the game's own netcode and has no chip. Ranked has no 3 vs 3, so no 3 vs 3 text ever says ROLLBACK.
// Subtitles: 22 characters or fewer; help: one line of the help band (about 105).
// FIX (test15 release review L5): the Quick Play tile keeps ROLLBACK, and its help says when the game's own room search (the fallback) gets it
inline constexpr const char* kQuickHelpText = "Joins an open room on your version, or opens the game's room search (rollback needs the same version).";
// FIX (test15 release review L6): Circle on the hand-off notice. A Create with a 1 VS 1 / 2 VS 2 chip has already saved the room mode (mode_saved:
// 1 or 2), so the line says so instead of "nothing was opened" alone. The notice line holds about 70 characters.
inline const char* stopped_text(int mode_saved)
{
    return mode_saved == 1 ? "Stopped. Room mode 1 VS 1 was saved; nothing was opened."
         : mode_saved == 2 ? "Stopped. Room mode 2 VS 2 was saved; nothing was opened."
         : "Stopped. Nothing was opened.";
}
inline const char* rank_sub(bool rb) { return rb ? "1 vs 1 and 2 vs 2." : "The game's netcode."; }
inline const char* rank_help(bool rb)
{
    return rb ? "Opens the game's Rank Match, played with rollback. 1 vs 1 and 2 vs 2. Everyone needs test15."
              : "Opens the game's Rank Match. It uses the game's own netcode, not rollback.";
}

inline PageView Flow::view(int w, int h) const
{
    PageView v;
    v.screen = screen; v.w = w; v.h = h;
    v.badge = snap.rollback ? "Rollback On" : "Rollback Off";
    v.version = snap.version;
    const jor::RoomList& L = snap.list;
    const std::string upd = L.updated_text(snap.now);
    const int open_n = L.rooms_open();
    // FIX (text review): the status plate, short enough for the space left of R1: "3 rooms open  |  2 s ago"
    const std::string age = upd.compare(0, 8, "updated ") == 0 ? upd.substr(8) : upd;
    const std::string status = !snap.list_on ? std::string("Room list off") : open_n >= 0 ? rooms_text(open_n) + " open  |  " + age
                             : !L.error().empty() && !L.in_flight() ? std::string("Server not reached") : upd;
    if (screen == S_HUB) {
        v.title = "Online Battle";
        for (int t = 0; t < kHubTabs; t++) {
            TabV tv; tv.label = hub_tab_text(t);
            tv.state = t == hub_tab ? TAB_ACTIVE : !hub_tab_enabled(t) ? TAB_DISABLED : (zone == Z_TABS && tab_focus == t) ? TAB_FOCUSED : TAB_INACTIVE;
            v.tabs.push_back(tv);
        }
        v.status = status;
        if (hub_tab == HT_PLAY) {
            const char* const k_tile_help[4] = { kQuickHelpText, rank_help(snap.ranked_rb),
                                                         kCodeLaterText, "Play one friend by IP address (restart needed)." };
            const char* tile_help = tile == T_CODE && code_on ? "Type the code a friend sent you." : k_tile_help[tile & 3];
            v.help = zone == Z_TABS && tab_focus == HT_WATCH ? "Watching matches is coming later." : zone == Z_MAIN ? tile_help
                   : zone == Z_SIDE ? "Cross: create a room to play this player again." : "L1 / R1: change tabs.";
            v.legend = { { G_CROSS, "Confirm" }, { G_CIRCLE, "Back" } };
            // FIX (text review): subtitles of 22 characters or fewer (they end where the tile's art begins)
            TileV q; q.name = "Quick Play"; q.sub = "Finds an open room."; q.chips = { { "ROLLBACK", 0 } }; q.hero = 2; q.box[0] = 0.36f; q.box[2] = 0.92f;
            TileV r; r.name = "Rank Match"; r.sub = rank_sub(snap.ranked_rb); if (snap.ranked_rb) r.chips = { { "ROLLBACK", 0 } }; r.hero = 8; r.box[0] = 0.40f; r.box[2] = 0.92f;
            TileV c; c.name = "Join with Code"; c.sub = code_on ? "Type a friend's code." : "Coming later."; c.off = !code_on; c.hero = 5; c.box[0] = 0.36f; c.box[2] = 0.90f;
            TileV d; d.name = "Direct Connection"; d.sub = "Play by IP address."; d.hero = 1; d.box[0] = 0.40f; d.box[2] = 0.92f;
            v.tiles = { q, r, c, d };
            v.tile_focus = zone == Z_MAIN ? tile : -1;
            v.recent_on = snap.recent_on;
            int used = 0;   // the visible rows show different icons where they can (four icons, four rows)
            for (size_t i = 0; i < snap.recent.size() && i < size_t(kRecentRows); i++) {
                RecentV rv; rv.name = snap.recent[i].name; rv.line = snap.recent[i].mode + "   |   " + snap.recent[i].when;
                rv.icon = icon_of(rv.name);
                for (int k = 0; k < 4 && (used >> rv.icon & 1); k++) rv.icon = (rv.icon + 1) & 3;
                used |= 1 << rv.icon;
                v.recent.push_back(rv);
            }
            v.recent_focus = zone == Z_SIDE ? recent_sel : -1;
        } else {
            v.help = "Join an open room, or press Square to make your own.";
            // FIX (text review): the Cross label says what Cross does where the focus is
            const char* cross = zone == Z_SIDE ? (side == 0 ? "Create a Room" : "Open") : zone == Z_TABS ? "Confirm" : "Join";
            v.legend = { { G_CROSS, cross }, { G_CIRCLE, "Back" }, { G_SQUARE, "Create a Room" }, { G_TRIANGLE, "Refresh" } };
            TileV c; c.name = "Create a Room"; c.sub = create_mode == 1 ? "Mode: 1 vs 1" : "Mode: 2 vs 2, CPU fill"; c.hero = 6; c.box[0] = 0.40f; c.box[2] = 0.92f;
            c.chips = { { "1 VS 1", !snap.one_ok ? 2 : create_mode == 1 ? 0 : 1 }, { "2 VS 2", create_mode == 1 ? 1 : 0 } };
            if (zone == Z_SIDE && side == 0)
                v.help = snap.one_ok ? std::string("Left / Right: pick 1 vs 1 or 2 vs 2. ") + kOneNewText : std::string(kOneOffText);
            TileV a; a.name = "All Rooms"; a.sub = open_n < 0 ? std::string("Every open room.") : rooms_text(open_n) + " open now.";
            a.hero = 3; a.box[0] = 0.40f; a.box[1] = 0.1f; a.box[2] = 0.80f;
            v.tiles = { c, a };
            v.side_focus = zone == Z_SIDE ? side : -1;
            for (const jor::RoomEntry& e : hub_rooms()) v.rooms.push_back(room_view(e, snap.rtt));
            v.room_sel = zone == Z_MAIN && !v.rooms.empty() ? std::min(room_sel, int(v.rooms.size()) - 1) : -1;
            v.rooms_note = "Newest first  |  " + upd;
            const int all = L.count(jor::Tab::All);
            if (all > kHubRoomRows) v.rooms_foot = std::to_string(all - kHubRoomRows) + " more in All Rooms";
            if (!snap.list_on) { v.state_title = "Room list off"; v.state_line1 = "Use Friendly Match > Search for a Room."; }
            else if (v.rooms.empty()) {
                if (!L.has_data()) { v.state_title = L.error().empty() ? "Looking for rooms..." : "Can't reach the server"; v.state_line1 = L.error().empty() ? "Asking the server for its room list." : sentence(L.error()); }
                else { v.state_title = "No open rooms"; v.state_line1 = "No one has a room open right now. Create one and friends can find it here."; }
            }
        }
    } else if (screen == S_ROOMS) {
        v.title = "Rooms";
        for (int t = 0; t < jor::kTabs; t++) {
            TabV tv; tv.label = jor::tab_text(jor::Tab(t));
            tv.state = t == filter ? TAB_ACTIVE : !jor::tab_enabled(jor::Tab(t)) ? TAB_DISABLED : TAB_INACTIVE;
            v.tabs.push_back(tv);
        }
        v.status = status;
        const std::vector<jor::RoomEntry> rv = page_rooms();
        if (rv.empty()) {
            v.help = !snap.list_on ? "Room list off. Use Friendly Match > Search for a Room." : "Create a Room, or wait: the list checks again every 5 s.";
            v.legend = { { G_CROSS, "Confirm" }, { G_CIRCLE, "Back" }, { G_SQUARE, "Create a Room" }, { G_TRIANGLE, "Refresh" } };
            v.empty_focus = empty_btn;
            v.create_sub = create_mode == 1 ? "1 vs 1" : "2 vs 2, CPU fill";
            if (!L.has_data() && !L.error().empty()) { v.state_title = "Can't reach the server"; v.state_line1 = sentence(L.error()); v.state_line2 = "Try again with Triangle, or check Online Settings."; }
            else if (!L.has_data()) { v.state_title = "Looking for rooms..."; v.state_line1 = "Asking the server for its room list."; }
            else { v.state_title = "No open rooms"; v.state_line1 = "No one has a room open right now."; v.state_line2 = "Create one and friends can find it here."; }
        } else {
            v.help = "Join a room, or press Square to make your own.";
            v.legend = { { G_CROSS, "Join" }, { G_CIRCLE, "Back" }, { G_SQUARE, "Create a Room" }, { G_TRIANGLE, "Refresh" } };
            const int sel = std::min(page_sel, int(rv.size()) - 1);
            const int top = scroll_top(page_top, sel, int(rv.size()), kPageRows);
            for (int i = top; i < int(rv.size()) && i < top + kPageRows; i++) v.rooms.push_back(room_view(rv[size_t(i)], snap.rtt));
            v.room_sel = sel - top;
            v.detail = room_view(rv[size_t(sel)], snap.rtt); v.has_detail = true;
            if (int(rv.size()) > kPageRows) v.rooms_foot = std::to_string(sel + 1) + " of " + std::to_string(rv.size());
        }
    } else if (screen == S_SETTINGS) {
        v.title = "Online Settings";
        for (int t = 0; t < kSetTabs; t++) { TabV tv; tv.label = set_tab_text(t); tv.state = t == set.tab ? TAB_ACTIVE : TAB_INACTIVE; v.tabs.push_back(tv); }
        v.status = "Saved when you leave";
        {   // FIX (text review): Cross says what it does on the focused row; the About tab has nothing to change
            const int fr = set.row();
            const char* cross = fr == SR_TEST ? "Test" : fr == SR_RESTORE ? "Restore" : set.cycles(fr) ? "Change" : "Edit";
            v.legend = set.editing() ? std::vector<LegendV>{ { G_CROSS, "OK" }, { G_CIRCLE, "Cancel" }, { G_SQUARE, "Delete" } }
                     : set.tab == ST_ABOUT ? std::vector<LegendV>{ { G_CIRCLE, "Back" } }
                     : set.row_off(fr) ? std::vector<LegendV>{ { G_CIRCLE, "Back" }, { G_SQUARE, "Defaults" } }   // greyed: Cross does nothing
                                           : std::vector<LegendV>{ { G_CROSS, cross }, { G_CIRCLE, "Back" }, { G_SQUARE, "Defaults" } };
        }
        const std::vector<int> r = set.rows(set.tab);
        const int top = scroll_top(set.top, set.sel, int(r.size()), kSetRows);
        for (int i = top; i < int(r.size()) && i < top + kSetRows; i++) {
            RowV row; row.label = set.label(r[size_t(i)]); row.value = set.value(r[size_t(i)]); row.cycles = set.cycles(r[size_t(i)]); row.off = set.row_off(r[size_t(i)]);
            row.sep = r[size_t(i)] == SR_TEST || (r[size_t(i)] == SR_RESTORE && (i == 0 || r[size_t(i) - 1] != SR_TEST));
            v.rows.push_back(row);
        }
        v.row_sel = r.empty() ? -1 : set.sel - top;
        v.picking = set.editing(); v.pick_pos = int(set.m.cpos);
        const int cur = set.row();
        if (set.tab == ST_CONNECTION) {
            v.help = set.editing() ? "Up / Down: letter   Left / Right: place   L1 / R1: ten letters" : "Pick the server your friends use. Everyone in a room needs the same one.";
            v.det_head = cur == jpno::R_RELAY ? "Relay" : cur == jpm::ROW_NAME ? "Online name" : "Server";
            v.det_text = { cur == jpno::R_RELAY ? "Used only if a direct path between the PCs fails and the server offers a relay. It adds some delay."
                         : cur == jpm::ROW_NAME ? "The name other players see in rooms: 3 to 16 letters, digits, - or _, starting with a letter."
                                                 : "The server lists rooms and connects players. The fight runs directly between your PCs." };
            const int ms = snap.rtt;
            v.det_facts.push_back({ "STATUS", !snap.list_on ? "Room list off" : L.has_data() ? "Connected  |  ~" + ms_text(ms) + " ms  |  " + std::to_string(std::max(open_n, 0)) + " rooms open"
                                                : !L.error().empty() ? "Not reached: " + sentence(L.error()) : "Not checked yet. Press Cross on Test connection." });
            if (snap.list_on && L.has_data()) { v.det_ms = ms; v.det_rest = "|  " + std::to_string(std::max(open_n, 0)) + " rooms open"; }
            v.det_facts.push_back({ "ADDRESS", snap.server.empty() ? std::string("(no server set)") : snap.server });
        } else if (set.tab == ST_NETCODE) {
            v.help = set.editing() ? "Up / Down: digit   Left / Right: place"
                   : set.row() == SR_MODE ? std::string(snap.one_ok ? "Room mode: what Create a Room makes. " + std::string(kOneNewText) : kOneOffText)
                   : "Everyone in a room needs the same netcode. Changes apply after a restart.";
            v.det_head = "Netcode";
            const int nc = set.m.nc;
            v.det_opts = { { "Rollback", "Friendly Match rooms, with rollback: your inputs show at once.", nc == jpno::NC_NATIVE },
                           { "Delay (PS3 netcode)", "The original netcode: both PCs wait a few frames.", nc == jpno::NC_DELAY },
                           { "Rollback by IP", "Connect to one PC by IP address when the game starts.", nc == jpno::NC_ROLLBACK },
                           { "Off", "No online play.", nc == jpno::NC_OFF } };
            if (set.m.net_on) v.det_text.push_back(set.status());   // FIX (text review): this session against what is saved, here too
        } else if (set.tab == ST_DISCORD) {
            v.help = set.row() == SR_DISCORD && snap.discord_app == 0 ? "Discord status isn't set up in this install."
                   : set.row() == SR_DISCORD && snap.discord_app == 2 ? "Turn On to show your game on Discord. Applies after a restart."
                   : "Your Discord status shows what you're playing. Friends can join your room from it.";
            v.det_head = "Discord";
            v.det_text = { "Needs the Discord app running on this PC. When you accept an invite, the game opens the room for you. Circle stops it.",
                           "Recent opponents keeps the online names of the players you meet, on this PC only. Off unless you turn it on." };
        } else {
            v.help = "Version and online status. Netcode changes apply after you restart the game.";
            v.det_head = "About";
            if (set.m.net_on) { v.det_text.push_back(set.status()); v.det_text.push_back(jpno::exclusion_line(set.m.nc)); }
            // FIX (text review): the version the main menu shows (release.txt), the one fact every tester needs; the settings file path is gone
            // (it wrapped out of the plate)
            v.det_facts.push_back({ "VERSION", snap.release.empty() ? std::string("Not shown in this build") : snap.release });
            v.det_text.push_back("Everyone in a room needs this version.");
            v.det_facts.push_back({ "SERVER", snap.server.empty() ? std::string("(no server set)") : snap.server });
        }
    } else {
        v.title = "Join with Code";
        v.help = "Up / Down: change letter   Left / Right: move";
        v.legend = { { G_CROSS, "Join" }, { G_CIRCLE, "Back" }, { G_SQUARE, "Delete" } };
        v.code = code; v.code_pos = code_pos;
    }
    if (!msg.empty()) { v.help = msg; v.help_err = msg_err; }
    else if (screen == S_SETTINGS && !set.msg.empty()) { v.help = set.msg; v.help_err = set.msg_err; }
    // the dialog
    v.dlg.kind = dlg; v.dlg.focus = dlg_btn;
    if (dlg == D_LOADING) {
        v.dlg.title = "Finding a room"; v.dlg.line1 = "Looking for an open room on your version."; v.dlg.line2 = "If none is found, the game's own room search opens.";
        const uint64_t s = ms_since(snap.now, dlg_since) / 1000;
        char t[16]; std::snprintf(t, sizeof t, "%u:%02u", unsigned(s / 60), unsigned(s % 60)); v.dlg.timer = t;
        v.dlg.buttons = { "Cancel" }; v.dlg.small = "Gives up after 30 s.";
    } else if (dlg == D_ERROR) {
        v.dlg.title = "Can't reach the server"; v.dlg.line1 = dlg_why.empty() ? "The server did not answer." : sentence(dlg_why);
        v.dlg.line2 = "Check your connection, or the server in Online Settings."; v.dlg.small = (snap.server.empty() ? std::string("No server set") : snap.server);
        v.dlg.buttons = { "Try Again", "Online Settings" };
    } else if (dlg == D_NOROOM) {
        v.dlg.title = "No room found"; v.dlg.line1 = "No one has a room open right now."; v.dlg.line2 = "Create one, or search again in a moment.";
        v.dlg.buttons = { "Create a Room", "Search Again" };
    } else if (dlg == D_UNSAVED) {
        v.dlg.title = "Not saved"; v.dlg.line1 = dlg_why; v.dlg.line2 = "Fix it, or leave without saving these changes.";
        v.dlg.buttons = { "Stay", "Leave Without Saving" };
    } else if (dlg == D_RESTORE) {
        v.dlg.title = std::string("Restore ") + set_tab_text(set.tab) + " defaults?"; v.dlg.line1 = Settings::restore_text(set.tab); v.dlg.line2 = "Saved when you leave.";
        v.dlg.buttons = { "Restore", "Cancel" };
    }
    return v;
}

}  // namespace jomb

#endif
