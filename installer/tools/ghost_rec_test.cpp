// Host test of installer/port/jsp/jsp_ghost_rec.h: the ghost recorder's switch, offline gate, file name, header, row packing (round trip,
// feed-CSV prefix), yaw and the fight span. No game, no GPU.
#include "../port/jsp/jsp_ghost_rec.h"
#include <cstdio>
#include <cmath>
#include <string>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jgr;

static int count(const std::string& s, char c) { int n = 0; for (char x : s) n += x == c; return n; }

int main()
{
    // the switch: off unless it starts with '1'
    CHECK(!key_on(nullptr) && !key_on("") && !key_on("0") && !key_on("off") && !key_on("yes"));
    CHECK(key_on("1") && key_on("1 "));
    CHECK(std::string(kKey) == "JSP_GHOST_RECORD");

    // the gate: only an offline mode with no session
    CHECK(gate(true, false, false, true));
    CHECK(!gate(false, false, false, true));       // switch off
    CHECK(!gate(true, true, false, true));         // a rollback session / re-run tick
    CHECK(!gate(true, false, true, false));        // the online battle mode
    CHECK(!gate(true, false, true, true));         // (cannot be both, but online wins)
    CHECK(!gate(true, false, false, false));       // no battle mode object (menus) or an unknown one

    // review G3: a failed write is remembered (a read-only stream stands in for a full disk)
    {
        const char* p = "ghost_rec_test_ro.tmp";
        if (FILE* w = std::fopen(p, "wb")) { std::fputs("x", w); std::fclose(w); }
        FILE* ro = std::fopen(p, "rb");
        bool err = false;
        CHECK(ro != nullptr);
        if (ro) { std::setvbuf(ro, nullptr, _IONBF, 0); put(ro, "abc", 3, &err); flush(ro, &err); std::fclose(ro); }
        CHECK(err);
        bool e2 = false; CHECK(!put(nullptr, "a", 1, &e2) && e2);
        FILE* ok = std::fopen(p, "wb"); bool e3 = false;
        CHECK(ok && put(ok, "row\n", 4, &e3)); if (ok) { flush(ok, &e3); std::fclose(ok); } CHECK(!e3);
        std::remove(p);
    }

    // file name
    Meta m; m.date = "20261129-153000"; m.chars[0] = 39; m.chars[1] = 17; m.chars[2] = 28; m.chars[3] = 6;
    CHECK(file_name(m) == "20261129-153000_39-17-28-6.csv");
    Meta m2; m2.date = "../../x:y"; m2.chars[0] = 5; m2.chars[2] = 7;
    CHECK(file_name(m2) == "_5-x-7-x.csv" || file_name(m2) == "nodate_5-x-7-x.csv");
    CHECK(file_name(m2).find('/') == std::string::npos && file_name(m2).find(':') == std::string::npos && file_name(m2).find('.') == file_name(m2).size() - 4);

    // columns and header
    const std::string cols = columns();
    CHECK(cols.rfind("tick,buttons,lx,ly,rx,ry,connected,", 0) == 0);   // the feed CSV prefix
    CHECK(count(cols, ',') + 1 == kColumns);
    CHECK(cols.find("f3_mot") != std::string::npos);
    CHECK(cols.find(",f3_mot,f0_aw,f1_aw,f2_aw,f3_aw,combo,f0_dmg,f1_dmg,f2_dmg,f3_dmg") != std::string::npos);   // format 2, then format 3, at the end
    CHECK(cols.size() > 7 && cols.compare(cols.size() - 7, 7, ",f3_dmg") == 0 && kColumns == kColumns2 + 5 && kColumns2 == kColumns1 + 4);
    m.build = "deadbeef"; m.stage = 11; m.time_limit = 300; m.ctl[0] = 0; m.ctl[1] = 2; m.team[0] = 0; m.team[2] = 1;
    const std::string h = header(m);
    CHECK(h.rfind("# jsp ghost recording, format 3\n", 0) == 0);
    CHECK(h.find("# build deadbeef\n") != std::string::npos && h.find("# stage 11\n") != std::string::npos);
    CHECK(h.find(" 39/0/0 17/2/-1 28/-1/1 6/-1/-1\n") != std::string::npos);
    CHECK(h.size() > cols.size() && h.compare(h.size() - cols.size() - 1, cols.size(), cols) == 0);

    // a row round trip
    Row r; r.tick = 1234; r.pad.buttons = 0x8040; r.pad.lx = 255; r.pad.ly = 0; r.pad.rx = 128; r.pad.ry = 127; r.pad.connected = true;
    r.timer = 287; r.vg[0] = 1200; r.vg[1] = 7500;
    r.f[0] = Fighter{ true, 1.25f, -0.5f, 30.125f, 271.5f, 81234, 100000, 90000, 1200, 2000, 88, 14 };
    r.f[2] = Fighter{ true, -3.0f, 0.0f, 0.001f, 0.0f, 0, 120000, 0, 0, 1000, 3, 0 };
    r.f[0].aw = 0x2090; r.f[2].aw = 0x100100;
    r.combo = 7; r.f[0].dmg = 0; r.f[2].dmg = 1250;
    char buf[1024];
    const int n = format_row(r, buf, sizeof buf);
    CHECK(n > 0 && buf[n - 1] == '\n' && (int)std::strlen(buf) == n);
    CHECK(std::string(buf).rfind("1234,32832,255,0,128,127,1,287,1200,7500,1,1.250,-0.500,30.125,271.5,81234,100000,90000,1200,2000,88,14,0,", 0) == 0);
    Row q;
    CHECK(parse_row(buf, &q));
    CHECK(q.tick == 1234 && q.pad.buttons == 0x8040 && q.pad.lx == 255 && q.pad.ly == 0 && q.pad.rx == 128 && q.pad.ry == 127 && q.pad.connected);
    CHECK(q.timer == 287 && q.vg[0] == 1200 && q.vg[1] == 7500);
    CHECK(q.f[0].ok && std::fabs(q.f[0].x - 1.25f) < 1e-4f && std::fabs(q.f[0].z - 30.125f) < 1e-4f && std::fabs(q.f[0].yaw - 271.5f) < 1e-3f);
    CHECK(q.f[0].hp == 81234 && q.f[0].hp_max == 100000 && q.f[0].hp_rec == 90000 && q.f[0].st == 1200 && q.f[0].st_max == 2000 && q.f[0].act == 88 && q.f[0].mot == 14);
    CHECK(!q.f[1].ok && q.f[1].act == -1 && q.f[1].mot == -1 && q.f[1].hp == 0);
    CHECK(q.f[2].ok && q.f[2].hp == 0 && q.f[2].hp_max == 120000 && q.f[2].act == 3 && std::fabs(q.f[2].x + 3.0f) < 1e-4f);
    CHECK(!q.f[3].ok);
    CHECK(q.f[0].aw == 0x2090 && q.f[1].aw == -1 && q.f[2].aw == 0x100100 && q.f[3].aw == -1);   // format 2: the action words
    CHECK(std::string(buf).find(",8336,-1,1048832,-1,7,0,-1,1250,-1\n") != std::string::npos);
    CHECK(q.combo == 7 && q.f[0].dmg == 0 && q.f[1].dmg == -1 && q.f[2].dmg == 1250 && q.f[3].dmg == -1);   // format 3
    // a format-2 row (no combo / damage) and a format-1 row (no action words either) still parse, with the missing fields unknown
    { std::string s2(buf); for (int i = 0; i < 5; i++) s2.erase(s2.rfind(',')); s2 += "\n"; Row o; CHECK(parse_row(s2.c_str(), &o) && o.f[2].aw == 0x100100 && o.combo == -1 && o.f[2].dmg == -1); }
    { std::string s1(buf); for (int i = 0; i < 9; i++) s1.erase(s1.rfind(',')); s1 += "\n"; Row o; CHECK(parse_row(s1.c_str(), &o) && o.f[0].mot == 14 && o.f[0].aw == -1 && o.combo == -1); }
    // player tags (format 2)
    CHECK(clean_name("Ann Lee_2-x!") == "Ann_Lee_2-x" && clean_name(nullptr).empty() && clean_name("\xC3\xA9t\xC3\xA9").size() == 1);
    CHECK(clean_name("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa").size() == 31);
    { Meta t = m; t.names[0] = "Ann"; t.names[2] = "Bob"; const std::string ht = header(t);
      CHECK(ht.find("# player 0 Ann\n") != std::string::npos && ht.find("# player 2 Bob\n") != std::string::npos && ht.find("# player 1") == std::string::npos);
      CHECK(ht.compare(ht.size() - cols.size() - 1, cols.size(), cols) == 0); }
    // the key config line
    { const uint32_t t[3] = { 0x1000, 0x2000, 0x80 }; CHECK(keyconfig_line(t, 3) == "# keyconfig 1000 2000 80\n"); }
    // the same line read as a feed row (load_feed's sscanf of the first 7 columns)
    { unsigned t = 0, bt = 0, lx = 0, ly = 0, rx = 0, ry = 0, cn = 0;
      CHECK(std::sscanf(buf, "%u,%u,%u,%u,%u,%u,%u", &t, &bt, &lx, &ly, &rx, &ry, &cn) == 7);
      CHECK(t == 1234 && bt == 0x8040 && lx == 255 && ly == 0 && rx == 128 && ry == 127 && cn == 1); }
    // short buffer, malformed lines
    CHECK(format_row(r, buf, 40) == -1);
    CHECK(!parse_row("# comment", &q) && !parse_row(cols.c_str(), &q) && !parse_row("1,2,3", &q) && !parse_row(nullptr, &q));
    { char b2[1024]; format_row(r, b2, sizeof b2); std::string s(b2); s.pop_back(); s += ",9"; CHECK(!parse_row(s.c_str(), &q)); }
    // CRLF tolerated
    { char b2[1024]; format_row(r, b2, sizeof b2); std::string s(b2); s.insert(s.size() - 1, "\r"); CHECK(parse_row(s.c_str(), &q) && q.f[0].mot == 14); }
    // a row is short: 4 full fighters well under 400 bytes
    { Row w; for (auto& f : w.f) f = Fighter{ true, -1234.567f, 99.999f, 1234.5f, 359.9f, 120000, 120000, 120000, 2000, 2000, 1999, 999 };
      w.tick = 4000000000u; w.timer = 2000000000; const int k = format_row(w, buf, sizeof buf); CHECK(k > 0 && k < 400); }

    // yaw
    CHECK(std::fabs(yaw_deg(0, 1) - 0) < 1e-3f && std::fabs(yaw_deg(1, 0) - 90) < 1e-3f && std::fabs(yaw_deg(0, -1) - 180) < 1e-3f);
    CHECK(std::fabs(yaw_deg(-1, 0) - 270) < 1e-3f && yaw_deg(0, 0) == 0.0f && yaw_deg(-1e-9f, 1) < 360.0f);

    // yaw from the game's radians
    CHECK(std::fabs(yaw_from_rad(0.0f)) < 1e-4f && std::fabs(yaw_from_rad(1.5707963f) - 90.0f) < 1e-3f);
    CHECK(std::fabs(yaw_from_rad(-1.5707963f) - 270.0f) < 1e-3f && std::fabs(yaw_from_rad(3.1415926f) - 180.0f) < 1e-3f);
    CHECK(std::fabs(yaw_from_rad(-3.1415926f) - 180.0f) < 1e-3f && yaw_from_rad(-1e-9f) < 360.0f && yaw_from_rad(-1e-9f) >= 0.0f);
    { const float nan = std::nanf(""); CHECK(yaw_from_rad(nan) == 0.0f && yaw_from_rad(1e30f) == 0.0f); }
    // the span: opens at once, survives a short flicker, closes after close_after ticks off
    Span sp(3);
    CHECK(sp.step(false) == Span::Ev::None && !sp.open());
    CHECK(sp.step(true) == Span::Ev::Open && sp.open());
    CHECK(sp.step(true) == Span::Ev::None);
    CHECK(sp.step(false) == Span::Ev::None && sp.step(false) == Span::Ev::None && sp.step(true) == Span::Ev::None && sp.open());
    CHECK(sp.step(false) == Span::Ev::None && sp.step(false) == Span::Ev::None && sp.step(false) == Span::Ev::Close && !sp.open());
    CHECK(sp.step(false) == Span::Ev::None && sp.step(true) == Span::Ev::Open);

    // ---- online: only confirmed frames leave NetPending ----
    CHECK(std::string(kOnlineKey) == "JSP_GHOST_RECORD_ONLINE");
    CHECK(net_gate(true, true) && !net_gate(true, false) && !net_gate(false, true) && !net_gate(false, false));
    CHECK(slot_of_unit(0) == 0 && slot_of_unit(1) == 2 && slot_of_unit(2) == 1 && slot_of_unit(3) == 3 && slot_of_unit(4) == -1);
    {
        Meta mo = m; mo.online = true; const std::string ho = header(mo);
        CHECK(ho.find("# online 1\n") != std::string::npos && header(m).find("# online") == std::string::npos);
        CHECK(ho.find("# side") == std::string::npos);
        // review P1: the peer's tag is a fixed word, never anything made from its name
        CHECK(std::string(kPeerTag) == "opponent" && clean_name(kPeerTag) == kPeerTag);
        // review P2: online recording per session from the live settings; both keys, and the recorder hooks installed at start-up
        CHECK(net_enabled("1", "1", true) && !net_enabled("1", "0", true) && !net_enabled("0", "1", true) && !net_enabled(nullptr, "1", true));
        CHECK(!net_enabled("1", nullptr, true) && !net_enabled("1", "1", false) && !net_enabled("", "", true));
        mo.side_opp = true; CHECK(header(mo).find("# online 1\n# side opponent\n") != std::string::npos);
        CHECK(ho.compare(ho.size() - cols.size() - 1, cols.size(), cols) == 0);
    }
    auto mk = [](int frame, int hp) { NetRow r; r.frame = frame; r.fight = true; r.r.f[0].ok = true; r.r.f[0].hp = hp; return r; };
    auto pads_of = [](uint16_t b0, uint16_t b2) { static Pad p[kFighters]; for (auto& x : p) x = Pad(); p[0].buttons = b0; p[2].buttons = b2; return p; };
    {
        NetPending np;
        std::vector<NetRow> out;
        for (int f = 0; f < 6; f++) { np.input(f, pads_of((uint16_t)(0x10 + f), (uint16_t)(0x20 + f))); np.put(mk(f, 100 + f)); }   // predicted saves 0..5
        np.take(-1, &out, 0); CHECK(out.empty() && np.pending() == 6);   // nothing final yet
        np.take(3, &out, 0);   // frames 0,1,2 are final
        CHECK(out.size() == 3 && out[0].frame == 0 && out[2].frame == 2 && np.emitted() == 2 && np.pending() == 3);
        CHECK(out[1].r.pad.buttons == 0x11 && out[1].pads[2].buttons == 0x21 && out[1].r.f[0].hp == 101);
        // a misprediction at frame 3: the rollback drops 4 and 5, the remote input of 3 arrives corrected, the re-saves put new rows
        np.drop_after(3); CHECK(np.pending() == 1);
        np.input(3, pads_of(0x13, 0x99));
        np.put(mk(3, 777));   // the re-save of 3 replaces the predicted one (and anything above it)
        np.put(mk(4, 778)); np.input(4, pads_of(0x14, 0x98));
        out.clear(); np.take(5, &out, 0);
        CHECK(out.size() == 2 && out[0].frame == 3 && out[0].r.f[0].hp == 777 && out[0].pads[2].buttons == 0x99 && out[1].r.f[0].hp == 778 && out[1].pads[2].buttons == 0x98);
        // a save of a frame already handed out is ignored (it cannot happen, but the file must never get a frame twice)
        np.put(mk(2, 5)); out.clear(); np.take(100, &out, 0); CHECK(out.empty());
        // a save below the newest held one drops everything above it (they were from before a rollback)
        np.put(mk(5, 1)); np.put(mk(6, 1)); np.put(mk(7, 1)); np.put(mk(6, 2)); CHECK(np.pending() == 2);
        out.clear(); np.take(100, &out, 0); CHECK(out.size() == 2 && out[1].frame == 6 && out[1].r.f[0].hp == 2);
        // frames come out strictly increasing whatever the order of calls
        bool inc = true; int last = -1; for (auto& r : out) { inc = inc && r.frame > last; last = r.frame; } CHECK(inc);
        // no input known for a frame: the pads stay "not connected"
        np.put(mk(9, 1)); out.clear(); np.take(10, &out, 0); CHECK(out.size() == 1 && !out[0].pads[0].connected && !out[0].r.pad.connected);
        // a stuck peer: at most kMax held, the oldest are dropped and counted
        NetPending big; for (int f = 0; f < (int)NetPending::kMax + 25; f++) big.put(mk(f, 0));
        CHECK(big.pending() == NetPending::kMax && big.lost() == 25);
        big.reset(); CHECK(big.pending() == 0 && big.lost() == 0 && big.emitted() == -1);
    }
    std::printf("ghost_rec_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
