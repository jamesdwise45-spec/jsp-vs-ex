// jsp_port_menu_model.h -- the Port Settings page's state machine (jpm::Menu) and its two OS-side interfaces (jpm::Backend, jpm::SettingsIO),
// moved out of jsp_port_menu.cpp unchanged so the online menus (jsp_online_menu_settings.h, layout B's Online Settings page) can reuse the exact
// Netcode save rules (jpm::Menu::net_save: the method that goes off is written first). No guest memory, no drawing, no OS calls: host-tested by
// installer/tools/port_menu_test.cpp and net_online_test.cpp (through jsp_port_menu.cpp) and installer/tools/online_menu_test.cpp.
#ifndef JSP_PORT_MENU_MODEL_H
#define JSP_PORT_MENU_MODEL_H

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "jsp_net_online.h"      // ENHANCEMENT (in-game netcode option): the Netcode choice Off / Delay / Rollback (host-tested: installer/tools/net_online_test.cpp)
#include "jsp_settings.h"        // the launcher's settings as data and the settings file model (host-tested: installer/tools/settings_test.cpp)

namespace jpm {

// Digital buttons as one mask: (DIGITAL2 << 8) | DIGITAL1 (cellPad.h CELL_PAD_CTRL_*; the same masks PAD_SCRIPT uses).
enum : uint16_t { BTN_START = 0x0008, BTN_UP = 0x0010, BTN_RIGHT = 0x0020, BTN_DOWN = 0x0040, BTN_LEFT = 0x0080,
                  BTN_L1 = 0x0400, BTN_R1 = 0x0800, BTN_CIRCLE = 0x2000, BTN_CROSS = 0x4000, BTN_SQUARE = 0x8000 };
enum Page { CLOSED = 0, MAIN = 1, ONLINE = 2, DISPLAY = 3, GRAPHICS = 4, CONTROLS = 5, KEYS = 6, PADBTNS = 7, LAUNCHER = 8 };
constexpr int kSettingsVisible = 8;   // rows shown at once on a settings page
// The settings pages' rows (jsp_settings.h has the data): a choice item, a key, a controller button, a link to a sub-page, "Reset".
struct SRow { enum Kind { ITEM, KEY, PADBTN, OPEN, RESET, JOIN } kind; int idx; Page target; };   // JOIN: "Player order" (starts the pad join, toolkit patch 7908)
// the Online page's rows: 0 Method, 1 Server, 2 Online name, 3 Community preset, 4 Save, 5 Discard changes.
enum : int { ROW_METHOD = 0, ROW_SERVER = 1, ROW_NAME = 2, ROW_PRESET = 3, ROW_SAVE = 4, ROW_DISCARD = 5, kEditRows = 6 };

// What the Online page edits (jsp_online.cpp's working copy in the game; a fake in the host test). Fields: 0 method, 1 server, 2 name, 3 preset.
struct Backend {
    virtual ~Backend() {}
    virtual bool begin(std::string& note) = 0;                         // (re)read the files; false: note says why
    virtual std::string row_text(int field) = 0;                       // display line of rows 0..3
    virtual std::string get_text(int field) = 0;                       // raw text of field 1 / 2
    virtual std::string set_text(int field, const std::string& v) = 0; // store; "" valid, else the hint
    virtual void cycle(int field, int dir) = 0;                        // method / preset, wraps
    virtual bool save(std::string& msg) = 0;                           // writes the files; msg: confirmation or reason
    virtual const char* charset(int field) = 0;                        // the letters the picker offers, in order
    virtual size_t max_len(int field) = 0;
    // ENHANCEMENT (in-game netcode option): the Netcode choice drives the method directly (defaults: a backend without them has no Netcode row use)
    virtual int method() { return 0; }                                   // 0 off, 1 re-psn, 2 community
    virtual void set_method(int) {}
    virtual std::string check() { return ""; }                           // "" when the working copy can be saved, else the reason
};

// The OS side of the settings pages (jsp_settings.cpp in the game; a fake in the host test).
struct SettingsIO {
    virtual ~SettingsIO() {}
    virtual bool load(std::string& text, std::string& note) = 0;       // the settings file; a missing file is fine (empty text)
    virtual bool save(const std::string& text, std::string& err) = 0;  // atomic write
    virtual const char* active(const char* key) = 0;                    // the value the running game started with (nullptr: unset)
    virtual void live(const char* key, const char* value) = 0;          // a live setting changed ("" = unset): the readers pick it up
    virtual int poll_vk(bool mouse) = 0;                                // a key held right now (Windows virtual-key code), 0 = none
    virtual std::string path() = 0;
    virtual void pad_join() {}                                          // start the player-order join (toolkit patch 7908); the page closes after it
};

// The Options panel's cursor struct (func_001C07F0: [0] total, [4] cursor, [8] visible, [0xC] top, [0x10] last).
// Returns true when it held the stock 5-row layout and was changed to 6 rows. The cursor is kept.
inline bool six_rows(int32_t* total, int32_t* visible, int32_t* last)
{
    if (*total != 5 || *visible != 5 || *last != 4) return false;
    *total = 6; *visible = 6; *last = 5;
    return true;
}
constexpr int kPortRow = 5;
inline int row_of(int32_t cursor, int32_t top) { return cursor - top; }   // func_001C0C88
// JSP_PORT_MENU: unset or empty = on (the default); a value starting with '0' = off; anything else = on.
inline bool port_menu_on(const char* v) { return !(v && v[0] == '0'); }

// The page's state machine; no guest memory, no drawing: everything the pad does.
struct Menu {
    Page page = CLOSED;
    int sel = 0;
    uint16_t prev = 0;
    bool wait_release = false;
    bool dirty = false;
    // the editable Online page. be == nullptr keeps the page read only.
    Backend* be = nullptr;
    int osel = 0;                 // selected row of the Online page
    bool editing = false;         // the character picker is open on field ef
    int ef = 0;
    std::string buf;              // picker text
    size_t cpos = 0;              // picker position; == buf.size() is the empty slot after the last letter
    std::string msg;              // line under the rows
    bool msg_err = false, edited = false;
    std::vector<std::string> events;   // for the log, drained by the glue
    // the settings pages (Display, Graphics, Controls, Launcher only). io == nullptr: no such pages (JSP_PORT_MENU_EDIT=0).
    SettingsIO* io = nullptr;
    jps::Model model;                  // the settings file as read when the page opened, with the changes since
    std::vector<SRow> srows;           // rows of the open settings page
    int ssel = 0, stop = 0;            // selected row, first visible row
    bool capturing = false, cap_armed = false;   // waiting for a key on a KEYS row (armed = all keys were up once)
    bool smsg_err = false;
    std::string smsg;                  // the line under the settings rows
    // ENHANCEMENT (in-game netcode option): the Netcode choice of the Online page (jsp_net_online.h). net_on: the page has the Netcode rows (needs be and io: the Rollback
    // keys live in play_settings.txt). Without them the page is the older one, row for row.
    bool net_on = false;
    int nc = 0, nc_saved = 0, nc_running = 0;   // working choice, saved choice, what this process started with (jpno::Netcode)
    bool nc_mods_off = false;                   // a gameplay mod set turned the game's own online off for this session (jpno::kKeyModsOff)
    jpno::Rollback rb;
    int delay_method = 1;               // the last Delay method (1 re-psn, 2 community): leaving Delay and coming back keeps it
    std::string net_note;

    bool active() const { return page != CLOSED || wait_release; }

    // One composed report. len = the report length (0: a drain read, nothing new, state does not advance).
    // in_port_row: the Options panel is open with the cursor on its sixth row. Returns true when the game must see
    // an empty report.
    bool feed(uint16_t raw, int len, bool in_port_row)
    {
        if (len == 0) return active();
        const uint16_t edge = (uint16_t)(raw & ~prev);
        prev = raw;
        if (wait_release) {
            if (raw != 0) return true;
            wait_release = false;
            return false;
        }
        if (page == CLOSED) {
            if (in_port_row && (edge & BTN_CROSS)) { page = MAIN; sel = 0; dirty = true; return true; }
            return false;
        }
        if (page == ONLINE && be) { feed_online(edge); return true; }
        if (page >= DISPLAY && page <= PADBTNS) { feed_settings(edge); return true; }
        if (page == LAUNCHER) { if (edge & (BTN_CIRCLE | BTN_CROSS)) back_to_main(LAUNCHER); return true; }
        const std::vector<Page> mr = main_rows();
        const int rows = page == MAIN ? (int)mr.size() : 0;
        if (rows && (edge & BTN_DOWN)) { sel = (sel + 1) % rows; dirty = true; }
        if (rows && (edge & BTN_UP)) { sel = (sel + rows - 1) % rows; dirty = true; }
        if (edge & BTN_CROSS) {
            if (page == MAIN) {
                const Page t = mr[(size_t)sel];
                if (t == ONLINE) enter_online();
                else if (t == CLOSED) close();
                else enter_settings(t);
            }
        }
        if (edge & BTN_CIRCLE) {
            if (page == ONLINE) back_to_main(ONLINE);
            else close();
        }
        return true;
    }
    // The main page's rows, top to bottom; CLOSED stands for "Close". The settings pages exist only with an io.
    std::vector<Page> main_rows() const
    {
        std::vector<Page> r;
        if (io) { r.push_back(DISPLAY); r.push_back(GRAPHICS); r.push_back(CONTROLS); }
        r.push_back(ONLINE);
        if (io) r.push_back(LAUNCHER);
        r.push_back(CLOSED);
        return r;
    }
    void back_to_main(Page from)
    {
        page = MAIN; dirty = true; sel = 0;
        const std::vector<Page> mr = main_rows();
        for (size_t i = 0; i < mr.size(); i++) if (mr[i] == from) sel = (int)i;
    }
    void close() { page = CLOSED; sel = 0; editing = false; capturing = false; wait_release = true; dirty = true; }
    bool take_dirty() { const bool d = dirty; dirty = false; return d; }

    void enter_online()
    {
        page = ONLINE; dirty = true; osel = 0; editing = false; edited = false; msg.clear(); msg_err = false;
        net_on = false; net_note.clear();
        if (be) { std::string note; const bool ok = be->begin(note); msg = note; msg_err = !ok; if (ok && io) { net_load(); if (!net_note.empty()) { msg = net_note; msg_err = true; } } }
    }
    // ENHANCEMENT (in-game netcode option): reads the saved Netcode (play_settings.txt + the backend's method) and what this process started with. A saved pair that is
    // both on (hand edit) shows as Off: the page never picks for the player, the game refuses it at start.
    void net_load()
    {
        std::string text, note;
        if (!io->load(text, note)) { net_note = note; return; }
        const jps::File f = jps::File::parse(text);
        rb = jpno::Rollback(); rb.load(f);
        nc_saved = jpno::saved_netcode(f, be->method());
        delay_method = be->method() ? be->method() : 1;
        nc_running = jpno::running_netcode([&](const char* k) { return io->active(k); });
        nc_mods_off = jpno::flag_on(io->active(jpno::kKeyModsOff));
        nc = nc_saved == jpno::NC_CONFLICT ? jpno::NC_OFF : nc_saved;
        if (nc_saved == jpno::NC_CONFLICT) { be->set_method(0); net_note = "Rollback and the game's own online are both on in the saved files; the game refuses both. Pick one and save."; }
        else if (rb.both_set) net_note = "Both a Rollback host port and a join address are saved; saving keeps only the one for the chosen role.";
        net_on = true; osel = 0;
    }
    // the rows of the Online page, top to bottom (row ids of jpno): the older page without net_on
    std::vector<int> orows() const
    {
        if (net_on) return jpno::rows_for(nc, rb.host, rb.repsn);
        return std::vector<int>{ ROW_METHOD, ROW_SERVER, ROW_NAME, ROW_PRESET, ROW_SAVE, ROW_DISCARD };
    }
    int orow() const { const std::vector<int> r = orows(); return r[(size_t)(osel < (int)r.size() ? osel : 0)]; }
    bool field_is_text_row(int row) const { return field_is_text(row) || (net_on && (row == jpno::R_PORT || row == jpno::R_JOIN)); }
    const char* field_charset(int f) const
    {
        if (net_on && f == jpno::R_PORT) return "0123456789";
        if (net_on && f == jpno::R_JOIN) return "0123456789.:";
        return be->charset(f);
    }
    size_t field_max_len(int f) const
    {
        if (net_on && f == jpno::R_PORT) return 5;
        if (net_on && f == jpno::R_JOIN) return 21;   // 255.255.255.255:65535
        return be->max_len(f);
    }
    // Netcode: Off / Delay / Rollback. Only one is on: the backend's method follows (Delay needs re-psn or a community server; Off and Rollback switch it off).
    void net_choose(int v)
    {
        if (nc == jpno::NC_DELAY && be->method()) delay_method = be->method();   // remember the Delay method before leaving it
        nc = v;
        be->set_method(v == jpno::NC_DELAY ? delay_method : v == jpno::NC_NATIVE ? 1 : 0);   // NC_NATIVE: the game's own online over re-psn, with rollback
        osel = 0; edited = true; msg = "Not saved yet."; msg_err = false; dirty = true;
        events.push_back(std::string("online edit: netcode ") + jpno::name_of(nc));
    }
    // Save: the method that goes OFF is written first, so a failed or interrupted save never leaves both on.
    bool net_save(std::string& m)
    {
        const bool rbon = nc == jpno::NC_ROLLBACK, native = nc == jpno::NC_NATIVE;
        std::string why = rbon ? rb.check() : be->check();
        if (why.empty() && rbon && rb.repsn && (be->get_text(ROW_SERVER).empty() || be->get_text(ROW_NAME).empty()))
            why = "Rollback over re-psn needs the server and online name of repsn.ini: set them under Delay first (they are kept).";
        if (!why.empty()) { m = why; return false; }
        auto write_file = [&](std::string& err) {
            std::string text, note;
            if (!io->load(text, note)) { err = note; return false; }
            jps::File f = jps::File::parse(text);
            // off writes JSP_ROLLBACK=0 when the line exists or the environment holds one (a file line wins over it). After a refused start resolve_env has set the process variable to 0 and
            // JSP_NET_REFUSED=1, so the original value is unknown: write the 0 then too, or the next start would inherit the old non-zero value and be refused again.
            if (native) rb.store_native(f);   // NC_NATIVE: JSP_ROLLBACK=1 without a role key
            else rb.store(f, rbon, jpno::flag_on(io->active(jpno::kKeyOn)) || jpno::flag_on(io->active(jpno::kKeyRefused)));
            return io->save(f.text(), err);
        };
        std::string err;
        if (native) {   // both on: the online settings first, then the rollback line
            if (!be->save(m)) return false;
            if (!write_file(err)) { m = "The online settings were saved, but the rollback line could not be: " + err; return false; }
        } else if (rbon) {
            if (!be->save(m)) return false;
            if (!write_file(err)) { if (nc_saved == jpno::NC_DELAY) nc_saved = jpno::NC_OFF; m = "The game's own online was switched off, but Rollback could not be saved: " + err; return false; }   // edited stays set: the choice is not saved
        } else {
            if (!write_file(err)) { m = err; return false; }
            if (!be->save(m)) { if (nc_saved == jpno::NC_ROLLBACK) nc_saved = jpno::NC_OFF; m = "Rollback was switched off, but the online settings could not be saved: " + m; return false; }
        }
        nc_saved = nc;
        m = native ? "Saved. Online Battle + rollback applies on the next start (Online Battle > Friendly Match)."
          : nc == jpno::NC_ROLLBACK ? std::string("Saved. Rollback (") + (rb.host ? "host, port " + rb.port : "join " + rb.join) + ") applies on the next start."
          : nc == jpno::NC_DELAY ? "Saved. Delay (the game's own online) applies on the next start."
          : "Saved. Online play is off from the next start.";
        return true;
    }
    static bool field_is_text(int row) { return row == ROW_SERVER || row == ROW_NAME; }

    // The Online page with a backend. Circle leaves without saving (the working copy is read again on the next visit: nothing changed on disk).
    void feed_online(uint16_t edge)
    {
        if (editing) { feed_picker(edge); return; }
        const int n = (int)orows().size();
        if (osel >= n) osel = n - 1;
        if (edge & BTN_DOWN) { osel = (osel + 1) % n; dirty = true; }
        if (edge & BTN_UP) { osel = (osel + n - 1) % n; dirty = true; }
        const int row = orow();   // ENHANCEMENT (in-game netcode option): the older page is the identity (row == osel)
        if ((edge & (BTN_LEFT | BTN_RIGHT)) && net_on && row == jpno::R_NETCODE) net_choose((nc + ((edge & BTN_LEFT) ? jpno::kNetcodeChoices - 1 : 1)) % jpno::kNetcodeChoices);
        else if ((edge & (BTN_LEFT | BTN_RIGHT)) && net_on && (row == jpno::R_CONN || row == jpno::R_RELAY)) {   // ENHANCEMENT (rollback over re-psn)
            if (row == jpno::R_CONN) { rb.repsn = !rb.repsn; if (osel >= (int)orows().size()) osel = (int)orows().size() - 1; }
            else rb.relay = !rb.relay;
            edited = true; msg = row == jpno::R_RELAY ? "Relay: used only if a direct path fails and the server offers it." : "Not saved yet."; msg_err = false; dirty = true;
            events.push_back(std::string("online edit: rollback ") + (row == jpno::R_CONN ? (rb.repsn ? "connection re-psn" : "connection direct IP") : (rb.relay ? "relay allowed" : "relay not allowed")));
        }
        else if ((edge & (BTN_LEFT | BTN_RIGHT)) && net_on && row == jpno::R_ROLE) {
            rb.host = !rb.host; edited = true; msg = "Not saved yet."; msg_err = false; dirty = true;
            events.push_back(std::string("online edit: rollback role ") + (rb.host ? "host" : "join"));
        }
        else if ((edge & (BTN_LEFT | BTN_RIGHT)) && (row == ROW_METHOD || row == ROW_PRESET)) {
            if (net_on && row == ROW_METHOD) be->set_method(be->method() == 1 ? 2 : 1);   // Delay: re-psn or a community server (Off is the Netcode row)
            else be->cycle(row, (edge & BTN_LEFT) ? -1 : 1);
            edited = true; msg = "Not saved yet."; msg_err = false; dirty = true;
            events.push_back("online edit: " + be->row_text(row));
        }
        if (edge & BTN_CROSS) {
            if (field_is_text_row(row)) {
                editing = true; ef = row; cpos = 0; dirty = true;
                buf = net_on && row == jpno::R_PORT ? rb.port : net_on && row == jpno::R_JOIN ? rb.join : be->get_text(row);
                cpos = buf.size();
                events.push_back(std::string("online edit: picker opened on ") + field_name(row));
            } else if (row == ROW_SAVE) {
                std::string m; const bool ok = net_on ? net_save(m) : be->save(m);
                msg = m; msg_err = !ok; if (ok) edited = false; dirty = true;
                events.push_back(std::string("online edit: save ") + (ok ? "ok: " : "refused: ") + m);
            } else if (row == ROW_DISCARD) {
                std::string note; const bool ok = be->begin(note);
                net_on = false; net_note.clear(); if (ok && io) net_load();
                edited = false; msg = ok ? "Changes discarded." : note; msg_err = !ok;
                if (!net_note.empty()) { msg = net_note; msg_err = true; }
                dirty = true;
                events.push_back("online edit: discarded");
            }
        }
        if (edge & BTN_CIRCLE) {
            events.push_back(std::string("online edit: back") + (edited ? " (unsaved changes dropped)" : ""));
            back_to_main(ONLINE);
        }
    }
    static const char* field_name(int row)
    {
        return row == ROW_SERVER ? "server" : row == jpno::R_PORT ? "rollback port" : row == jpno::R_JOIN ? "rollback host address" : "name";
    }

    // ---- the settings pages ----
    void enter_settings(Page t)
    {
        std::string text, note;
        if (!io->load(text, note)) { smsg = note; smsg_err = true; dirty = true; return; }   // stays on the main page
        model.f = jps::File::parse(text);
        smsg.clear(); smsg_err = false;
        open_settings(t, 0);
        events.push_back(std::string("settings: page ") + page_name(t) + " (" + io->path() + ")");
    }
    static const char* page_name(Page p)
    {
        return p == DISPLAY ? "Display" : p == GRAPHICS ? "Graphics" : p == CONTROLS ? "Controls" : p == KEYS ? "Keys" : p == PADBTNS ? "Controller buttons" : "";
    }
    void open_settings(Page t, int sel_row)
    {
        page = t; ssel = sel_row; stop = 0; capturing = false; dirty = true;
        rebuild_rows();
    }
    // the rows of the open page (rebuilt after every change: the Controls page shows the key or the controller list by the input mode)
    void rebuild_rows()
    {
        srows.clear();
        auto items = [&](jps::Group g) { for (int i = 0; i < jps::k_item_count; i++) if (jps::k_items[i].group == g) srows.push_back({ SRow::ITEM, i, CLOSED }); };
        if (page == DISPLAY) { items(jps::G_DISPLAY); srows.push_back({ SRow::RESET, 0, CLOSED }); }
        else if (page == GRAPHICS) { items(jps::G_GRAPHICS); srows.push_back({ SRow::RESET, 0, CLOSED }); }
        else if (page == CONTROLS) {
            items(jps::G_CONTROLS);
            if (model.mode() == 2) srows.push_back({ SRow::OPEN, 0, PADBTNS }); else srows.push_back({ SRow::OPEN, 0, KEYS });
            srows.push_back({ SRow::JOIN, 0, CLOSED });   // ENHANCEMENT: choose the player order by pressing a button on each pad
        }
        else if (page == KEYS) { for (int a = 0; a < jps::k_action_count; a++) srows.push_back({ SRow::KEY, a, CLOSED }); srows.push_back({ SRow::RESET, 0, CLOSED }); }
        else if (page == PADBTNS) { for (int b = 0; b < jps::k_padbtn_count; b++) srows.push_back({ SRow::PADBTN, b, CLOSED }); srows.push_back({ SRow::RESET, 0, CLOSED }); }
        const int n = (int)srows.size();
        if (ssel >= n) ssel = n - 1;
        if (ssel < 0) ssel = 0;
        if (ssel < stop) stop = ssel;
        if (ssel >= stop + kSettingsVisible) stop = ssel - kSettingsVisible + 1;
    }
    // the text of the right-hand column and whether the running game still has the old value
    std::string row_label(const SRow& r) const
    {
        switch (r.kind) {
        case SRow::ITEM: return jps::k_items[r.idx].label;
        case SRow::KEY: return jps::k_actions[r.idx].label;
        case SRow::PADBTN: return jps::k_padbtns[r.idx].label;
        case SRow::OPEN: return r.target == KEYS ? "Keys" : "Controller buttons";
        case SRow::JOIN: return "Player order";
        default: return "Reset this page to the defaults";
        }
    }
    std::string row_value(const SRow& r) const
    {
        switch (r.kind) {
        case SRow::ITEM: return model.saved_text(jps::k_items[r.idx]);
        case SRow::KEY: return capturing && r.idx == srows[(size_t)ssel].idx ? (model.mode() == 1 ? "key or mouse button..." : "press a key...") : jps::key_name(model.key_vk(r.idx));
        case SRow::PADBTN: return jps::k_xbutton_names[model.pad_btn(r.idx)];
        case SRow::OPEN: return "Cross: open";
        case SRow::JOIN: return "Cross: start";
        default: return "";
        }
    }
    bool row_pending(const SRow& r) const
    {
        if (r.kind != SRow::ITEM) return false;
        return model.pending(jps::k_items[r.idx], [&](const char* k) { return io->active(k); });
    }
    // Saves the file after a change; a live item is also handed to its reader. what: for the log.
    void commit(const std::string& what, const jps::Item* live_item)
    {
        std::string err;
        if (!io->save(model.f.text(), err)) { smsg = err; smsg_err = true; events.push_back("settings: NOT saved: " + err); dirty = true; return; }
        smsg_err = false; dirty = true;
        bool live = false;
        if (live_item && live_item->apply == jps::LIVE) {
            std::string v; model.f.get(live_item->key, v);
            io->live(live_item->key, v.c_str());
            live = true;
        }
        if (live) smsg = "Saved. Applied now.";
        else if (live_item || what.compare(0, 4, "key ") == 0 || what.compare(0, 7, "button ") == 0) smsg = "Saved. Applies on the next start.";
        else smsg = "Saved.";
        events.push_back("settings: " + what + (live ? " (saved, applied now)" : " (saved)"));
    }
    void feed_settings(uint16_t edge)
    {
        if (capturing) { feed_capture(edge); return; }
        const int n = (int)srows.size();
        if (edge & BTN_DOWN) { ssel = (ssel + 1) % n; dirty = true; }
        if (edge & BTN_UP) { ssel = (ssel + n - 1) % n; dirty = true; }
        if (edge & (BTN_DOWN | BTN_UP)) {
            if (ssel < stop) stop = ssel;
            if (ssel >= stop + kSettingsVisible) stop = ssel - kSettingsVisible + 1;
            if (ssel == 0) stop = 0;
        }
        const SRow r = srows[(size_t)ssel];
        const int dir = (edge & BTN_LEFT) ? -1 : (edge & BTN_RIGHT) ? 1 : (edge & BTN_CROSS) ? 1 : 0;
        if (dir && r.kind == SRow::ITEM) {
            const jps::Item& it = jps::k_items[r.idx];
            model.cycle(it, dir);
            rebuild_rows();
            commit(std::string(it.key) + "=" + it.values[model.saved_index(it) < 0 ? 0 : model.saved_index(it)], &it);
        } else if (dir && r.kind == SRow::PADBTN) {
            const int cur = model.pad_btn(r.idx);
            model.set_pad_btn(r.idx, ((cur + dir) % jps::k_xbutton_count + jps::k_xbutton_count) % jps::k_xbutton_count);
            commit(std::string("button ") + jps::k_padbtns[r.idx].id + " = " + jps::k_xbuttons[model.pad_btn(r.idx)], nullptr);
        } else if ((edge & BTN_CROSS) && r.kind == SRow::KEY) {
            capturing = true; cap_armed = false; smsg.clear(); smsg_err = false; dirty = true;
        } else if ((edge & BTN_CROSS) && r.kind == SRow::OPEN) {
            open_settings(r.target, 0);
        } else if ((edge & BTN_CROSS) && r.kind == SRow::JOIN) {
            // ENHANCEMENT: every device's first press takes the next player; the page closes, the join text shows on the game screen
            io->pad_join();
            events.push_back("settings: player order join started");
            close();
            return;
        } else if ((edge & BTN_CROSS) && r.kind == SRow::RESET) {
            if (page == DISPLAY) model.reset_group(jps::G_DISPLAY);
            else if (page == GRAPHICS) model.reset_group(jps::G_GRAPHICS);
            else if (page == KEYS) model.reset_keys();
            else if (page == PADBTNS) model.reset_pad_btns();
            // live items go back to the defaults at once
            if (page == GRAPHICS) {
                for (int i = 0; i < jps::k_item_count; i++)
                    if (jps::k_items[i].group == jps::G_GRAPHICS && jps::k_items[i].apply == jps::LIVE) {
                        std::string v; model.f.get(jps::k_items[i].key, v); io->live(jps::k_items[i].key, v.c_str());
                    }
            }
            commit(std::string("reset ") + page_name(page), nullptr);
            if (!smsg_err) smsg = page == GRAPHICS ? "Defaults saved. Some apply on the next start." : "Defaults saved. Applies on the next start.";
        }
        if (edge & BTN_CIRCLE) {
            if (page == KEYS || page == PADBTNS) { open_settings(CONTROLS, 0); for (int i = 0; i < (int)srows.size(); i++) if (srows[(size_t)i].kind == SRow::OPEN) { ssel = i; } rebuild_rows(); }
            else back_to_main(page);
            events.push_back("settings: back");
        }
    }
    // Waiting for a key on a KEYS row. Esc, or Circle on a controller, cancels; F11 stays the fullscreen key.
    void feed_capture(uint16_t edge)
    {
        const int vk = io->poll_vk(model.mode() == 1);
        if (!cap_armed) { if (vk == 0) cap_armed = true; return; }   // a key still held from the press that started the capture is not a binding
        if (vk == 0) {
            if (edge & BTN_CIRCLE) { capturing = false; smsg = "Cancelled."; smsg_err = false; dirty = true; }
            return;
        }
        if (vk == 0x1B) { capturing = false; smsg = "Cancelled."; smsg_err = false; dirty = true; return; }
        if (vk == 0x7A) { smsg = "F11 is kept for fullscreen."; smsg_err = true; dirty = true; return; }
#ifdef JSP_ROLLBACK_BUILD
        { const char* rb = std::getenv("JSP_ROLLBACK"); if (vk == 0x78 && rb && *rb && rb[0] != '0') { smsg = "F9 is kept for the rollback cancel key."; smsg_err = true; dirty = true; return; } }
#endif
        const SRow r = srows[(size_t)ssel];
        model.set_key(r.idx, vk);
        capturing = false;
        commit(std::string("key ") + jps::k_actions[r.idx].id + " = " + jps::vk_text(vk), nullptr);
    }

    // The character picker: Up/Down the letter at the position (L1/R1 by ten), Left/Right the position, Square deletes,
    // Cross accepts, Circle cancels. The empty slot after the last letter takes the first letter on Up/Down: that appends.
    void feed_picker(uint16_t edge)
    {
        const char* cs = field_charset(ef); const int n = (int)std::strlen(cs);
        const size_t mx = field_max_len(ef);
        int step = 0;
        if (edge & BTN_DOWN) step += 1;
        if (edge & BTN_UP) step -= 1;
        if (edge & BTN_R1) step += 10;
        if (edge & BTN_L1) step -= 10;
        if (step && n > 0) {
            if (cpos >= buf.size()) {
                if (buf.size() < mx) { buf.push_back(cs[step > 0 ? 0 : n - 1]); }
            } else {
                const char* at = std::strchr(cs, buf[cpos]);
                int i = at ? (int)(at - cs) : 0;
                i = ((i + step) % n + n) % n;
                buf[cpos] = cs[i];
            }
            dirty = true;
        }
        if ((edge & BTN_LEFT) && cpos > 0) { cpos--; dirty = true; }
        if ((edge & BTN_RIGHT) && cpos < buf.size()) { cpos++; dirty = true; }
        if ((edge & BTN_SQUARE) && !buf.empty()) {
            if (cpos >= buf.size()) { buf.pop_back(); cpos = buf.size(); }
            else buf.erase(cpos, 1);
            dirty = true;
        }
        if (edge & BTN_CROSS) {
            std::string hint;
            if (net_on && ef == jpno::R_PORT) { rb.port = buf; if (!buf.empty() && !jpno::valid_port(buf)) hint = "Not a valid port: a number from 1 to 65535."; }
            else if (net_on && ef == jpno::R_JOIN) { rb.join = buf; if (!buf.empty() && !jpno::valid_join(buf)) hint = "Not a valid address: IP:port, for example 192.0.2.10:36200."; }
            else hint = be->set_text(ef, buf);
            editing = false; edited = true; dirty = true;
            msg = hint.empty() ? "Not saved yet." : hint; msg_err = !hint.empty();
            events.push_back(std::string("online edit: ") + field_name(ef) + " set to '" + buf + "'" + (hint.empty() ? " (valid)" : " (not valid yet)"));
        } else if (edge & BTN_CIRCLE) {
            editing = false; dirty = true;
            events.push_back("online edit: picker cancelled");
        }
    }
};

}  // namespace jpm

#endif
