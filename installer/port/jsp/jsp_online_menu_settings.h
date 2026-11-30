// jsp_online_menu_settings.h -- ENHANCEMENT (online menus, layout B, stage 1; JSP_ONLINE_MENU_B=1, off by default): the Online Settings page's
// model: four tabs (Connection, Netcode, Discord, About) over the SAME keys and save rules as the Port Settings > Online page (jpm::Menu of
// jsp_port_menu_model.h: the Netcode choice Off / Delay / Rollback / Online Battle + rollback, jsp_online.cpp's working copy of repsn.ini and
// community.ini, the Rollback keys of play_settings.txt), plus five existing play_settings.txt switches the game already reads at start
// (JSP_ROLLBACK_PING, JSP_ROLLBACK_BADGE, JSP_DISCORD, JSP_DISCORD_AUTO_NAV, JSP_ONLINE_RECENT). One new key (test15): JSP_DISCORD_SERVICE.
//
// What differs from the old page (the reason the page is behind JSP_ONLINE_MENU_B and off by default): there are no Save / Discard rows.
// Changes are SAVED WHEN YOU LEAVE (Circle), with jpm::Menu::net_save (the method that goes off is written first). Back never throws changes
// away: a working copy that cannot be saved keeps the page open with the reason, and only an explicit "Leave without saving" in the dialog
// drops it. Restore defaults (Square, asks first) restores only this tab's switches (listed in restore_text), never the server or online name.
// Pure (no Windows, no game memory, no drawing); the backend and the settings file come through jpm::Backend / jpm::SettingsIO.
// Host-tested by installer/tools/online_menu_test.cpp with fakes of both.
#ifndef JSP_ONLINE_MENU_SETTINGS_H
#define JSP_ONLINE_MENU_SETTINGS_H

#include "jsp_port_menu_model.h"
#include "jsp_online_menu_layout.h"
#include "jsp_net_1v1.h"   // jsp1::kModeKey / kSwitchKey: lane K's keys, read here, never redefined

#include <string>
#include <vector>

namespace jomb {

enum SetTab { ST_CONNECTION = 0, ST_NETCODE = 1, ST_DISCORD = 2, ST_ABOUT = 3, kSetTabs = 4 };
inline const char* set_tab_text(int t) { return t == ST_CONNECTION ? "Connection" : t == ST_NETCODE ? "Netcode" : t == ST_DISCORD ? "Discord" : "About"; }

// Row ids: jpno::R_* (0..11, the old page's rows) plus the page's own.
enum : int { SR_TEST = 100, SR_PING = 101, SR_BADGE = 102, SR_DISCORD = 103, SR_AUTONAV = 104, SR_RECENT = 105, SR_RESTORE = 106, SR_MODE = 107, SR_MENUAUTO = 108 };

// The play_settings.txt switches, with the readers' own rules for "on" (read once at the game's start; JSP_ONLINE_MODE is read per link and is
// also set live when saved). SR_MODE: on = 1 vs 1, written "1v1" / "2v2" (jsp_net_1v1.h mode_from).
struct Extra { int row; const char* key; const char* label; bool dflt; };
inline constexpr int kExtras = 7;
inline const Extra* extras()
{
    static const Extra e[kExtras] = {
        { SR_PING, "JSP_ROLLBACK_PING", "Ping counter in fights", true },              // jsp_net_badge.h ping_key_on: only '0...' hides it
        { SR_BADGE, "JSP_ROLLBACK_BADGE", "Rollback stats in fights", false },          // jsp_net_badge.h: on when set and not '0...'
        { SR_DISCORD, "JSP_DISCORD", "Discord status", true },                  // jsp_discord.cpp: "0" turns it off
        { SR_AUTONAV, "JSP_DISCORD_AUTO_NAV", "Join from Discord", true },   // jsp_net_native.cpp: '0...' turns it off
        { SR_RECENT, "JSP_ONLINE_RECENT", "Recent opponents", false },   // jsp_online_recent.h enabled: exactly "1"
        { SR_MENUAUTO, "JSP_MENU_AUTO", "Auto menu presses after a match", false },   // jsp_menu_auto.h jma::on: exactly "1" (default off)
        { SR_MODE, jsp1::kModeKey, "Room mode", false },                               // jsp_net_1v1.h mode_from: "1v1" / "1" = 1 vs 1
    };
    return e;
}
inline int extra_index(int row) { for (int i = 0; i < kExtras; i++) if (extras()[i].row == row) return i; return -1; }
// the value as its reader sees it (v = the file's value, nullptr = no line)
inline bool extra_on(int i, const char* v)
{
    switch (extras()[i].row) {
    case SR_PING: return !(v && v[0] == '0');
    case SR_BADGE: return jpno::flag_on(v);
    case SR_DISCORD: return !(v && v[0] == '0' && !v[1]);
    case SR_AUTONAV: return !(v && v[0] == '0');
    case SR_MODE: return jsp1::mode_from(v) == jsp1::ONE;
    default: return v && v[0] == '1' && !v[1];
    }
}

// FIX (test14 tester logs): the Discord row as the presence sees it at start (jsp_discord.cpp jdp::choose_app_id), not only "not 0": with no
// JSP_DISCORD_APP_ID it read On while every start logged "Rich Presence off: no Discord application set". app: 1 = JSP_DISCORD_APP_ID is set,
// 2 = only the build's offered service names an application, 0 = none (always off).
// FIX (test15 review 6): with only the service's application the opt-in is JSP_DISCORD_SERVICE=1 (svc; jsp_discord_state.h kServiceOptInKey),
// which only this row writes when the player turns it On: a JSP_DISCORD=1 that test14 wrote (Restore, or Off then On, when it did nothing) is
// no consent. v = the JSP_DISCORD line (0 = off before anything), svc = the JSP_DISCORD_SERVICE line; nullptr = no line.
inline constexpr const char* kDiscordServiceKey = "JSP_DISCORD_SERVICE";   // = jdp::kServiceOptInKey
inline constexpr const char* kDiscordNoAppText = "This build has no Discord app set, so Discord status stays Off.";
inline bool discord_row_on(const char* v, int app, const char* svc)
{
    if (v && v[0] == '0' && !v[1]) return false;
    return app == 1 || (app == 2 && svc && svc[0] == '1' && !svc[1]);
}

inline const char* extra_text(int i, bool on) { return extras()[i].row == SR_MODE ? (on ? "1v1" : "2v2") : on ? "1" : "0"; }
inline constexpr const char* kOneNewText = "In 1 vs 1 the joiner's game must agree, or the room plays 2 vs 2.";
inline constexpr const char* kOneOffText = "1 vs 1 is switched off on this PC.";
inline constexpr const char* kCodeLaterText = "Room codes are coming later.";   // FIX (text review): Join with Code is greyed until a code is shown somewhere
// The host's room mode written as the Settings page saves it (the settings file, then live, so the next link offers it). 1 = 1 vs 1, 2 = 2 vs 2.
inline bool write_room_mode(jpm::SettingsIO& io, int mode, std::string& err)
{
    std::string text, note;
    if (!io.load(text, note)) { err = note.empty() ? std::string("the settings file was not read") : note; return false; }
    jps::File f = jps::File::parse(text);
    const char* v = mode == 1 ? "1v1" : "2v2";
    f.set(jsp1::kModeKey, v);
    if (!io.save(f.text(), err)) return false;
    io.live(jsp1::kModeKey, v);
    return true;
}

// The four netcode choices as this page names them (the order is jpno's: the Netcode row cycles them as before).
inline const char* netcode_value(int nc)
{
    return nc == jpno::NC_NATIVE ? "Rollback" : nc == jpno::NC_ROLLBACK ? "Rollback by IP" : nc == jpno::NC_DELAY ? "Delay (PS3 netcode)" : "Off";
}

class Settings {
public:
    jpm::Menu m;                       // the old page's model: be, io, nc, rb, the picker; its page field is unused here
    int tab = ST_CONNECTION, sel = 0, top = 0;
    bool loaded = false;               // enter() read the files
    bool ex[kExtras] = {}, ex0[kExtras] = {};   // the switches: working copy, and as read
    bool ex_line[kExtras] = {};        // the file had a line for it
    bool one_ok = true;                // JSP_ONLINE_1V1 is not 0 on this PC: 1 vs 1 can be chosen (else Room mode stays 2 vs 2, greyed)
    int discord_app = 1;               // jsp_discord_app_state(): 1 = JSP_DISCORD_APP_ID set, 2 = only the build's service, 0 = none (discord_row_on)
    std::string msg; bool msg_err = false;
    std::vector<std::string> events;

    bool editing() const { return m.editing; }
    bool extras_edited() const { for (int i = 0; i < kExtras; i++) if (ex[i] != ex0[i]) return true; return false; }
    bool edited() const { return m.edited || extras_edited(); }
    // a switch's value with no line in the file, as its reader sees it (the Discord row's depends on the application: discord_row_on)
    bool dflt(int i) const { return extras()[i].row == SR_DISCORD ? discord_row_on(nullptr, discord_app, nullptr) : extras()[i].dflt; }
    // FIX (test15 review 6): the Discord row's key: JSP_DISCORD_SERVICE when only the build's service names an application
    const char* key_of(int i) const { return extras()[i].row == SR_DISCORD && discord_app == 2 ? kDiscordServiceKey : extras()[i].key; }
    // FIX (test15 review 6): greyed, cannot change: the Discord row with no application at all (it would write a dormant opt-in)
    bool row_off(int r) const { return r == SR_DISCORD && discord_app == 0; }

    // Reads the files (the old page's enter_online plus the five switches). be may be null (JSP_PORT_MENU_EDIT=0): the page is read only.
    void enter(jpm::Backend* be, jpm::SettingsIO* io, int tab0)
    {
        m = jpm::Menu(); m.be = be; m.io = io;
        tab = tab0; sel = 0; top = 0; msg.clear(); msg_err = false; loaded = false;
        for (int i = 0; i < kExtras; i++) { ex[i] = ex0[i] = dflt(i); ex_line[i] = false; }
        if (!be) { msg = "Read only: change these in the settings window."; return; }
        m.enter_online();
        msg = m.msg; msg_err = m.msg_err;
        if (io) {
            std::string text, note;
            if (io->load(text, note)) {
                const jps::File f = jps::File::parse(text);
                for (int i = 0; i < kExtras; i++) {
                    std::string v, dv;
                    ex_line[i] = f.get(key_of(i), v);
                    const char* pv = ex_line[i] ? v.c_str() : nullptr;
                    if (extras()[i].row == SR_DISCORD) {   // the JSP_DISCORD line, and (service only) the opt-in line
                        const bool has_dd = f.get(extras()[i].key, dv);
                        ex[i] = ex0[i] = discord_row_on(has_dd ? dv.c_str() : nullptr, discord_app, discord_app == 2 ? pv : nullptr);
                    } else ex[i] = ex0[i] = extra_on(i, pv);
                }
            }
        }
        loaded = true;
        fix_sel();
        events.push_back(std::string("settings: open on ") + set_tab_text(tab));
    }

    // The rows of a tab, top to bottom (the old page's rows_for split over Connection and Netcode, without Save / Discard).
    std::vector<int> rows(int t) const
    {
        std::vector<int> r;
        if (!m.be) return r;
        const int nc = m.net_on ? m.nc : -1;
        if (t == ST_CONNECTION) {
            if (!m.net_on || nc == jpno::NC_DELAY) r.push_back(jpm::ROW_METHOD);
            if (!m.net_on || nc != jpno::NC_OFF) { r.push_back(jpm::ROW_SERVER); r.push_back(jpm::ROW_NAME); }
            if (!m.net_on || (nc == jpno::NC_DELAY && m.be->method() == 2)) r.push_back(jpm::ROW_PRESET);
            if (m.net_on && nc == jpno::NC_NATIVE) r.push_back(jpno::R_RELAY);
            r.push_back(SR_TEST);
            if (m.net_on) r.push_back(SR_RESTORE);
        } else if (t == ST_NETCODE) {
            if (m.net_on) {
                r.push_back(jpno::R_NETCODE);
                if (nc == jpno::NC_ROLLBACK) {
                    r.push_back(jpno::R_CONN); r.push_back(jpno::R_ROLE);
                    r.push_back(m.rb.repsn ? jpno::R_RELAY : m.rb.host ? jpno::R_PORT : jpno::R_JOIN);
                }
            }
            if (m.io) { r.push_back(SR_MODE); r.push_back(SR_PING); r.push_back(SR_BADGE); r.push_back(SR_MENUAUTO); r.push_back(SR_RESTORE); }
        } else if (t == ST_DISCORD) {
            if (m.io) { r.push_back(SR_DISCORD); r.push_back(SR_AUTONAV); r.push_back(SR_RECENT); r.push_back(SR_RESTORE); }
        }
        return r;
    }
    int row() const { const std::vector<int> r = rows(tab); return r.empty() ? -1 : r[size_t(std::min(sel, int(r.size()) - 1))]; }
    void fix_sel()
    {
        const int n = int(rows(tab).size());
        if (sel >= n) sel = n - 1;
        if (sel < 0) sel = 0;
        top = scroll_top(top, sel, n, kSetRows);
    }
    void set_tab(int t) { tab = (t % kSetTabs + kSetTabs) % kSetTabs; sel = 0; top = 0; fix_sel(); }

    bool text_row(int r) const { return r == jpm::ROW_SERVER || r == jpm::ROW_NAME || (m.net_on && (r == jpno::R_PORT || r == jpno::R_JOIN)); }
    bool cycles(int r) const { return r != SR_TEST && r != SR_RESTORE && !text_row(r) && !row_off(r) && r >= 0; }
    std::string label(int r) const
    {
        switch (r) {
        case jpm::ROW_METHOD: return "Server type";
        case jpm::ROW_SERVER: return "Server";
        case jpm::ROW_NAME: return "Online name";
        case jpm::ROW_PRESET: return "Community preset";
        case jpno::R_NETCODE: return "Netcode";
        case jpno::R_CONN: return "Connection";
        case jpno::R_ROLE: return "Role";
        case jpno::R_PORT: return "Port";
        case jpno::R_JOIN: return "Host address";
        case jpno::R_RELAY: return "Relay if direct fails";
        case SR_TEST: return "Test connection";
        case SR_RESTORE: return "Restore defaults";
        default: { const int i = extra_index(r); return i >= 0 ? extras()[i].label : ""; }
        }
    }
    // the backend's display line "Name: value" -> the value
    static std::string after_colon(const std::string& s) { const size_t c = s.find(": "); return c == std::string::npos ? s : s.substr(c + 2); }
    std::string value(int r) const
    {
        if (m.editing && m.ef == r) return m.buf;
        switch (r) {
        case jpm::ROW_METHOD: case jpm::ROW_SERVER: case jpm::ROW_NAME: case jpm::ROW_PRESET: {
            if (!m.be) return "";
            const std::string v = r == jpm::ROW_SERVER || r == jpm::ROW_NAME ? m.be->get_text(r) : after_colon(m.be->row_text(r));
            return v.empty() ? std::string("(not set)") : v;
        }
        case jpno::R_NETCODE: return netcode_value(m.nc);
        case jpno::R_CONN: return m.rb.repsn ? "Server room" : "Direct IP";
        case jpno::R_ROLE: return m.rb.repsn ? (m.rb.host ? "Host (create a room)" : "Join (oldest room)") : (m.rb.host ? "Host (others join you)" : "Join (a host's address)");
        case jpno::R_PORT: return m.rb.port;
        case jpno::R_JOIN: return m.rb.join.empty() ? std::string("(not set)") : m.rb.join;
        case jpno::R_RELAY: return m.rb.relay ? "On" : "Off";
        case SR_TEST: case SR_RESTORE: return "";
        case SR_MODE: { const int i = extra_index(r); return !one_ok ? "2 vs 2  (1 vs 1 off)" : ex[i] ? "1 vs 1" : "2 vs 2"; }
        default: { const int i = extra_index(r); return i >= 0 ? (ex[i] ? "On" : "Off") : ""; }
        }
    }

    enum Result { NONE = 0, TEST = 1, ASK_RESTORE = 2 };
    // One pad edge on the page (L1 / R1 and Square / Circle are the caller's, except inside the picker, which takes them all).
    Result feed(uint16_t edge)
    {
        using namespace jpm;
        if (m.editing) {   // the old page's picker, as it is (Up/Down letter, L1/R1 by ten, Left/Right place, Square delete, Cross ok, Circle cancel)
            m.feed_picker(edge);
            if (!m.editing) { msg = m.msg; msg_err = m.msg_err; }
            take_events();
            return NONE;
        }
        const std::vector<int> r = rows(tab);
        const int n = int(r.size());
        if (n == 0) return NONE;
        if (edge & BTN_DOWN) { sel = (sel + 1) % n; msg.clear(); }
        if (edge & BTN_UP) { sel = (sel + n - 1) % n; msg.clear(); }
        fix_sel();
        const int row = r[size_t(sel)];
        const int dir = (edge & BTN_LEFT) ? -1 : (edge & BTN_RIGHT) ? 1 : (edge & BTN_CROSS) && cycles(row) ? 1 : 0;
        if (dir) change(row, dir);
        else if (edge & BTN_CROSS) {
            if (text_row(row)) {
                m.editing = true; m.ef = row; m.dirty = true;
                m.buf = m.net_on && row == jpno::R_PORT ? m.rb.port : m.net_on && row == jpno::R_JOIN ? m.rb.join : m.be->get_text(row);
                m.cpos = m.buf.size();
                events.push_back(std::string("settings: picker opened on ") + label(row));
            } else if (row == SR_TEST) return TEST;
            else if (row == SR_RESTORE) return ASK_RESTORE;
        }
        take_events();
        return NONE;
    }
    // Left / Right on a row: the old page's rules (feed_online), and the switches.
    void change(int row, int dir)
    {
        using namespace jpm;
        if (row == jpno::R_NETCODE && m.net_on) {
            m.net_choose((m.nc + (dir < 0 ? jpno::kNetcodeChoices - 1 : 1)) % jpno::kNetcodeChoices);
        } else if (row == jpno::R_CONN && m.net_on) {
            m.rb.repsn = !m.rb.repsn; m.edited = true;
            m.events.push_back(std::string("online edit: rollback ") + (m.rb.repsn ? "connection re-psn" : "connection direct IP"));
        } else if (row == jpno::R_RELAY && m.net_on) {
            m.rb.relay = !m.rb.relay; m.edited = true;
            m.events.push_back(std::string("online edit: rollback ") + (m.rb.relay ? "relay allowed" : "relay not allowed"));
        } else if (row == jpno::R_ROLE && m.net_on) {
            m.rb.host = !m.rb.host; m.edited = true;
            m.events.push_back(std::string("online edit: rollback role ") + (m.rb.host ? "host" : "join"));
        } else if (row == ROW_METHOD || row == ROW_PRESET) {
            if (m.net_on && row == ROW_METHOD) m.be->set_method(m.be->method() == 1 ? 2 : 1);
            else m.be->cycle(row, dir);
            m.edited = true;
            m.events.push_back("online edit: " + m.be->row_text(row));
        } else {
            const int i = extra_index(row);
            if (i < 0) return;
            if (row == SR_MODE && !one_ok) { msg = kOneOffText; msg_err = false; return; }   // greyed: stays 2 vs 2
            if (row_off(row)) { msg = kDiscordNoAppText; msg_err = false; return; }   // FIX (test15 review 6): greyed: stays Off, nothing written
            ex[i] = !ex[i];
            events.push_back(std::string("settings: ") + key_of(i) + (row == SR_MODE ? (ex[i] ? " 1v1" : " 2v2") : ex[i] ? " on" : " off") + " (not saved yet)");
        }
        msg = row == jpno::R_RELAY ? "Relay: used only if a direct path fails and the server offers it."
            : row == SR_MODE ? std::string(kOneNewText) + " Saved when you leave." : "Saved when you leave.";
        msg_err = false;
        fix_sel();
        take_events();
    }
    // What Restore defaults does on a tab (the confirm dialog shows it): never the server, the online name or the netcode choice.
    static const char* restore_text(int t)
    {
        return t == ST_CONNECTION ? "Relay if direct fails goes Off. Your server, online name and netcode stay."
             : t == ST_NETCODE ? "Ping counter On, rollback stats Off, auto menu presses Off. Your netcode and room mode stay."
             : t == ST_DISCORD ? "Discord status as installed, Join from Discord On."
             : "Nothing to restore here.";
    }
    void restore(int t)
    {
        if (t == ST_CONNECTION && m.net_on) { if (m.rb.relay) { m.rb.relay = false; m.edited = true; } }
        else if (t == ST_NETCODE) {
            if (m.net_on) {
                jpno::Rollback d; d.relay = m.rb.relay; d.join = m.rb.join; d.port = m.rb.port;   // the Direct IP address and the port stay
                if (d.host != m.rb.host || d.port != m.rb.port || d.join != m.rb.join || d.repsn != m.rb.repsn) { d.both_set = m.rb.both_set; m.rb = d; m.edited = true; }
            }
            ex[extra_index(SR_PING)] = true; ex[extra_index(SR_BADGE)] = false; ex[extra_index(SR_MENUAUTO)] = false;
        } else if (t == ST_DISCORD) {
            ex[extra_index(SR_DISCORD)] = dflt(extra_index(SR_DISCORD));   // FIX (test14 logs): as installed (offer only), never an opt-in
            ex[extra_index(SR_AUTONAV)] = true; ex[extra_index(SR_RECENT)] = false;
        }
        msg = "Defaults restored on this tab. Saved when you leave."; msg_err = false;
        events.push_back(std::string("settings: defaults restored on ") + set_tab_text(t) + " (not saved yet)");
        fix_sel();
    }

    struct Leave { bool ok = true; bool wrote = false; std::string msg; };
    // Circle: save what changed. ok = false: nothing more was written and msg says why (the page stays open).
    Leave leave()
    {
        Leave L;
        if (m.editing) { m.editing = false; }   // an open picker is cancelled first (its text was never taken)
        if (!m.be || !edited()) { events.push_back("settings: left, nothing to save"); return L; }
        if (m.edited) {
            std::string why;
            L.ok = m.net_on ? m.net_save(why) : m.be->save(why);
            L.msg = why;
            if (!L.ok) { events.push_back("settings: NOT saved: " + why); take_events(); return L; }
            m.edited = false; L.wrote = true;
        }
        if (extras_edited()) {
            std::string text, note, err;
            if (!m.io || !m.io->load(text, note)) { L.ok = false; L.msg = m.io ? note : "No settings file."; events.push_back("settings: switches NOT saved: " + L.msg); return L; }
            jps::File f = jps::File::parse(text);
            for (int i = 0; i < kExtras; i++) {
                if (ex[i] == ex0[i]) continue;
                if (!ex_line[i] && ex[i] == dflt(i)) continue;   // back to the default and never written: keep the file as it was
                if (row_off(extras()[i].row)) continue;            // FIX (test15 review 6): never a dormant Discord line
                f.set(key_of(i), extra_text(i, ex[i]));
                if (extras()[i].row == SR_DISCORD && discord_app == 2 && ex[i]) {   // On: a JSP_DISCORD=0 would still keep it off
                    std::string dv;
                    if (f.get(extras()[i].key, dv) && dv == "0") f.set(extras()[i].key, "1");
                }
            }
            if (!m.io->save(f.text(), err)) { L.ok = false; L.msg = err; events.push_back("settings: switches NOT saved: " + err); return L; }
            for (int i = 0; i < kExtras; i++) {
                if (ex[i] != ex0[i] && extras()[i].row == SR_MODE) m.io->live(extras()[i].key, extra_text(i, ex[i]));   // read per link: applies now
                if (ex[i] != ex0[i]) ex_line[i] = true;
                ex0[i] = ex[i];
            }
            L.wrote = true;
            if (L.msg.empty()) L.msg = "Saved. Applies on the next start.";
        }
        events.push_back("settings: saved on leave: " + L.msg);
        take_events();
        return L;
    }
    // "Leave without saving" (only from the dialog): the files were never written; the working copy is read again next time.
    void drop()
    {
        if (m.be) { std::string note; m.be->begin(note); }   // the backend's working copy back to the files (as the old page's Discard)
        m.edited = false; m.editing = false;
        for (int i = 0; i < kExtras; i++) ex[i] = ex0[i];
        events.push_back("settings: left without saving (the player chose it)");
    }

    // the old page's status line (this session against what is saved) and its exclusion rule, for the About tab
    std::string status() const
    {
        if (!m.net_on) return "";
        bool restart = false;
        return jpno::status_line(m.nc_running, m.nc_saved, &restart, m.nc_mods_off);
    }
private:
    void take_events() { for (auto& e : m.events) events.push_back(e); m.events.clear(); }
};

}  // namespace jomb

#endif
