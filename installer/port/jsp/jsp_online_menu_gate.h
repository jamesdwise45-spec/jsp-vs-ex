// jsp_online_menu_gate.h -- ENHANCEMENT (online menus, layout B; JSP_ONLINE_MENU_B=1, OFF by default): the decisions of the game glue
// (jsp_online_menu.cpp), pure so installer/tools/online_menu_test.cpp drives them with fakes. The glue reads the game (the pads, the main
// list, the autopilot, the join target, the worker's first frame) and does what this says.
//
//   - install: the switch is exactly "1", the US 1.00 build and the game's own online on; anything else installs nothing.
//   - release: when a page closes, every button held at that moment (and a stick held out) stays hidden from the game, the port's menu code
//     and the autopilot until it is let go, so a held Circle is not a second Back (the two-page main menu would flip to its top page) and a
//     held Cross is not a press under a hand-off script (it would open Online Battle itself).
//   - open: input is dropped until the page has been shown once (the first open loads the disc art), at most kDropMaxMs (a failed overlay
//     or thread must not leave the pads dead), and Circle closes the page even then; the hub closes when a drive it did not start begins (a
//     Discord Join, a test script) or when the main list has been gone for kListGoneMs (the game left the main menu).
//   - first: a pad filter installed later than the menus' own (JSP_ROLLBACK_PICK's, at the first online session) runs before it, so it calls
//     release_first() at its top; the menus' filter then skips its own release for that report (each report is masked exactly once).
// Threads: the pad thread only (no lock): the glue's closed path takes no lock at all.
//   - join: a join target set for a hand-off is given up when the drive ends without joining, or when the drive was refused.
#ifndef JSP_ONLINE_MENU_GATE_H
#define JSP_ONLINE_MENU_GATE_H

#include "jsp_online_menu_flow.h"

#include <cstdint>
#include <cstdlib>

namespace jomb {

inline bool install_menu_b(const char* value, bool us_build, bool game_online) { return menu_b_on(value) && us_build && game_online; }
// JSP_PORT_MENU_EDIT=0 keeps the settings read only, as on the old page (jsp_port_menu.cpp: a value starting with '0')
inline bool settings_editable(const char* v) { return !(v && v[0] == '0'); }

inline constexpr uint64_t kListGoneMs = 500;   // the main list gone this long under the hub: the game moved on, the hub closes
inline constexpr uint64_t kDropMaxMs = 3000;   // input counts after this even if the page never showed (the overlay or a thread failed)
inline constexpr int kGatePorts = 8;

class Gate {
public:
    enum Open { FEED = 0, DROP, CLOSE_DRIVE, CLOSE_LIST, CLOSE_USER };

    // ---- release after a close -----------------------------------------------------------------------------------------------------
    void closed() { for (int p = 0; p < kGatePorts; p++) armed_[p] = true; }
    // Every port's report while no page is open, before anything else reads it. Returns the buttons hidden this time.
    uint16_t release(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
    {
        if (port >= uint32_t(kGatePorts)) return 0;
        if (first_[port]) { first_[port] = false; return 0; }   // an earlier filter masked this report already
        const uint16_t raw = *b;
        const bool out = stick_out(*lx, *ly);
        if (armed_[port]) { armed_[port] = false; mask_[port] = raw; stick_[port] = out; }
        const uint16_t hidden = uint16_t(raw & mask_[port]);
        *b = uint16_t(raw & ~mask_[port]);
        mask_[port] = uint16_t(mask_[port] & raw);   // let go once: free again
        if (stick_[port]) { if (out) { *lx = 0x80; *ly = 0x80; } else stick_[port] = false; }
        return hidden;
    }
    // the same, from a pad filter that runs before the menus' own; the menus' filter skips its release for this report
    uint16_t release_first(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
    {
        if (port >= uint32_t(kGatePorts)) return 0;
        first_[port] = false;
        const uint16_t h = release(port, b, lx, ly);
        first_[port] = true;
        return h;
    }
    bool holding(uint32_t port) const { return port < uint32_t(kGatePorts) && (armed_[port] || mask_[port] || stick_[port]); }

    // ---- while a page is open --------------------------------------------------------------------------------------------------------
    void opened(uint64_t now, bool hub, bool nav_busy) { gone_since_ = 0; hub_ = hub; nav_at_open_ = nav_busy; opened_at_ = now; prev_ = 0xFFFF; }
    // port 0, every report while open. shown: the worker has published the page once since it opened. raw: port 0's own buttons.
    Open open_tick(uint64_t now, bool shown, bool nav_busy, bool main_list, uint16_t raw = 0)
    {
        const uint16_t edge = uint16_t(raw & ~prev_);
        prev_ = raw;
        if (nav_busy && !nav_at_open_) return CLOSE_DRIVE;
        if (!nav_busy) nav_at_open_ = false;
        if (hub_) {   // the settings page alone (from Port Settings) sits over the Options panel: no main list there
            if (main_list) gone_since_ = 0;
            else if (!gone_since_) gone_since_ = now ? now : 1;
            else if (ms_since(now, gone_since_) >= kListGoneMs) return CLOSE_LIST;
        }
        if (shown || ms_since(now, opened_at_) >= kDropMaxMs) return FEED;
        return (edge & B_CIRCLE) ? CLOSE_USER : DROP;   // not on screen yet: only Circle counts (it leaves)
    }

    // ---- the join target of a hand-off -----------------------------------------------------------------------------------------------
    void join_set(uint64_t room) { join_ = room; driving_ = false; }
    void join_driving() { driving_ = join_ != 0; }
    uint64_t join_room() const { return join_; }
    // port 0 while closed: true = give the target up now (jsp_discord_join_done(0)). state / room: jsp_discord_join_state.
    bool join_tick(bool nav_busy, int state, uint64_t state_room)
    {
        if (!join_) return false;
        if (driving_ && nav_busy) return false;
        const uint64_t mine = join_;
        join_ = 0; driving_ = false;
        return state != 0 && state_room == mine;   // still pointed at our room (a later Discord Join's room is not ours to drop)
    }

    static bool stick_out(uint16_t lx, uint16_t ly) { return std::abs(int(lx) - 128) > 48 || std::abs(int(ly) - 128) > 48; }

private:
    uint16_t mask_[kGatePorts] = {};
    bool armed_[kGatePorts] = {}, stick_[kGatePorts] = {}, first_[kGatePorts] = {};
    uint64_t gone_since_ = 0, opened_at_ = 0; uint16_t prev_ = 0xFFFF;
    bool hub_ = false, nav_at_open_ = false;
    uint64_t join_ = 0; bool driving_ = false;
};

}  // namespace jomb

#endif
