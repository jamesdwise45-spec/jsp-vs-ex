// Host test of installer/port/jsp/jsp_online_rooms.h: the ROOM_LIST parse, the Matching2 attribute pack and the port advert, the mode and netcode
// labels (3v3 is never rollback), the list model (newest first, tabs All / 1v1 / 2v2 / 3v3, pages, pacing, staleness) and the ping helpers.
// No game, no server, no sockets.
#include "../port/jsp/jsp_online_rooms.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jor;

static void put16(std::string& s, unsigned v) { s += (char)(v >> 8); s += (char)v; }
static void put32(std::string& s, uint32_t v) { put16(s, v >> 16); put16(s, v & 0xFFFF); }
static void put64(std::string& s, uint64_t v) { put32(s, (uint32_t)(v >> 32)); put32(s, (uint32_t)v); }
static std::string attr_int(uint16_t id, uint32_t v) { std::string s; put16(s, id); s += (char)0; put32(s, v); return s; }
static std::string attr_bin(uint16_t id, const std::string& b) { std::string s; put16(s, id); s += (char)1; put16(s, (unsigned)b.size()); s += b; return s; }
struct R { uint64_t id; const char* owner; int cur, max; uint32_t flags; std::string ext; };
static std::string room_list(int total, const std::vector<R>& rs)
{
    std::string s; put16(s, total); put16(s, (unsigned)rs.size());
    for (const R& r : rs) {
        put64(s, r.id);
        char o[16] = {}; std::strncpy(o, r.owner, 16); s.append(o, 16);
        s += (char)r.cur; s += (char)r.max; put32(s, r.flags); put16(s, (unsigned)r.ext.size()); s += r.ext;
    }
    return s;
}
static WirePage parse(const std::string& s) { WirePage p; CHECK(parse_room_list((const uint8_t*)s.data(), s.size(), &p)); return p; }

int main()
{
    // ---- wire ----
    {
        const std::string game_ext = attr_int(0x4C, 7) + attr_bin(0x55, "abc");
        const std::string s = room_list(3, { { 41, "Alice", 1, 4, 0, game_ext }, { 42, "Bob_the_sixteen!", 2, 4, 0x80000000u, "" } });
        WirePage p = parse(s);
        CHECK(p.total == 3 && p.rooms.size() == 2);
        CHECK(p.rooms[0].id == 41 && p.rooms[0].owner == "Alice" && p.rooms[0].cur == 1 && p.rooms[0].max == 4 && p.rooms[0].external == game_ext);
        CHECK(p.rooms[1].owner == "Bob_the_sixteen!" && p.rooms[1].flags == 0x80000000u);   // a full 16-byte name without a NUL
        const std::vector<Attr> a = parse_attrs(game_ext);
        CHECK(a.size() == 2 && a[0].id == 0x4C && a[0].kind == 0 && a[0].num == 7 && a[1].id == 0x55 && a[1].bin == "abc");
        // malformed: short, cut inside an entry, a blob past the end, bytes left over
        WirePage q;
        CHECK(!parse_room_list((const uint8_t*)s.data(), 3, &q));
        CHECK(!parse_room_list((const uint8_t*)s.data(), s.size() - 1, &q) && q.rooms.empty());
        const std::string extra = s + "x";
        CHECK(!parse_room_list((const uint8_t*)extra.data(), extra.size(), &q));
        CHECK(parse_room_list((const uint8_t*)"\0\0\0\0", 4, &q) && q.total == 0 && q.rooms.empty());
        CHECK(parse_attrs(attr_int(1, 2).substr(0, 5)).empty());   // a cut int attribute is dropped
    }
    // ---- advert ----
    {
        Advert a; a.build = 0x1234abcdu; a.mode = Mode::M2v2; a.rollback = true; a.host_rtt_ms = 45; a.name = "  Friday;night=fights|  ";
        const std::string t = make_advert(a);
        CHECK(t == "jsr=1;ver=1234abcd;mode=2v2;rb=1;lock=0;rtt=45;name=Fridaynightfights");
        const Advert b = parse_advert(t);
        CHECK(b.ok && b.build == 0x1234abcdu && b.mode == Mode::M2v2 && b.rollback && !b.locked && b.host_rtt_ms == 45 && b.name == "Fridaynightfights");
        CHECK(parse_advert("jsr=1;mode=3v3;ver=00000001;new=x;lock=1").ok);                      // order and unknown keys
        CHECK(parse_advert("jsr=1;mode=3v3;ver=00000001;lock=1").locked);
        CHECK(!parse_advert("jsr=2;ver=00000001;mode=2v2").ok);
        CHECK(!parse_advert("jsr=1;ver=0000001;mode=2v2").ok);                                   // 7 digits
        CHECK(!parse_advert("jsr=1;ver=0000000G;mode=2v2").ok);
        CHECK(!parse_advert("jsr=1;ver=00000001;mode=4v4").ok);
        CHECK(parse_advert("jsr=1;ver=00000001;mode=1v1;rtt=99999").host_rtt_ms == -1);
        Advert l; l.build = 1; l.mode = Mode::M1v1; l.name = std::string(40, 'x');
        CHECK(parse_advert(make_advert(l)).name.size() == kNameMax);
        // found in a pack as the last attribute, after the game's own
        const std::string ext = attr_int(0x4C, 1) + attr_bin(0x55, "zz") + attr_bin(kAdvertAttr, t);
        CHECK(advert_of(ext).ok && advert_of(ext).mode == Mode::M2v2);
        CHECK(!advert_of(attr_int(0x4C, 1)).ok);
        CHECK(!advert_of(attr_int(kAdvertAttr, 1)).ok);   // an int with the id is not an advert
    }
    // ---- modes and netcode: 3v3 is never rollback ----
    {
        CHECK(mode_from_places(2) == Mode::M1v1 && mode_from_places(4) == Mode::M2v2 && mode_from_places(3) == Mode::M2v2);
        CHECK(mode_from_places(6) == Mode::M3v3 && mode_from_places(8) == Mode::Unknown && mode_from_places(0) == Mode::Unknown);
        CHECK(places(Mode::M3v3) == 6 && places(Mode::M1v1) == 2);
        for (int p = 1; p <= 6; p++) for (int mp = 2; mp <= 4; mp++) CHECK(!netcode_for(Mode::M3v3, p, mp).rollback);
        CHECK(netcode_for(Mode::M2v2, 2, 2).rollback);
        CHECK(!netcode_for(Mode::M2v2, 3, 2).rollback && netcode_for(Mode::M2v2, 3, 4).rollback && netcode_for(Mode::M2v2, 4, 4).rollback);
        CHECK(!netcode_for(Mode::M2v2, 4, 3).rollback);
        CHECK(netcode_for(Mode::M1v1, 2, 2).rollback);
        CHECK(in_tab(Mode::M3v3, Tab::T3v3) && in_tab(Mode::M3v3, Tab::All) && !in_tab(Mode::M3v3, Tab::T2v2) && !in_tab(Mode::Unknown, Tab::T1v1));
        CHECK(std::string(tab_text(Tab::T3v3)) == "3 vs 3");
    }
    // ---- entries ----
    {
        Context c; c.own_build = 0xaaaa0001u; c.max_players_setting = 2;
        Advert a3; a3.build = c.own_build; a3.mode = Mode::M3v3; a3.rollback = true; a3.name = "Six pack";
        const RoomEntry e3 = make_entry(WireRoom{ 9, "Cara", 2, 6, 0, attr_bin(kAdvertAttr, make_advert(a3)) }, c);
        CHECK(e3.mode == Mode::M3v3 && e3.mode_from_advert && !e3.rollback && e3.players_text() == "2/6" && e3.ver == Ver::Match && e3.display_name() == "Six pack");
        const RoomEntry g1 = make_entry(WireRoom{ 10, "Dan", 1, 4, 0, attr_int(0x4C, 3) }, c);   // the game's own room: 4 places, no advert
        CHECK(g1.mode == Mode::M2v2 && !g1.mode_from_advert && g1.rollback && g1.ver == Ver::Unknown && g1.display_name() == "Dan's room" && g1.players_text() == "1/4");
        const RoomEntry g3 = make_entry(WireRoom{ 11, "Eve", 3, 4, 0, "" }, c);                 // I would be the 4th human: no rollback at setting 2
        CHECK(!g3.rollback);
        c.max_players_setting = 4;
        CHECK(make_entry(WireRoom{ 11, "Eve", 3, 4, 0, "" }, c).rollback);
        Advert other = a3; other.build = 0xbbbb0002u; other.mode = Mode::M2v2;
        const RoomEntry eo = make_entry(WireRoom{ 12, "Fay", 1, 4, 0, attr_bin(kAdvertAttr, make_advert(other)) }, c);
        CHECK(eo.ver == Ver::Other && !eo.rollback);
        Advert off = a3; off.mode = Mode::M1v1; off.rollback = false;
        CHECK(!make_entry(WireRoom{ 13, "Gus", 1, 2, 0, attr_bin(kAdvertAttr, make_advert(off)) }, c).rollback);
        CHECK(make_entry(WireRoom{ 14, "", 0, 2, 0, "" }, c).display_name() == "Open room");
    }
    // ---- the list ----
    {
        Context c; c.own_build = 1;
        RoomList L(c);
        CHECK(L.query_due(0) && L.next_start() == 0 && !L.has_data() && L.rooms_open() == -1 && L.updated_text(0) == "Not updated yet" && L.stale(0));
        L.requested(1000);
        CHECK(!L.query_due(1500, true) && L.updated_text(1200) == "Searching...");
        Advert a1; a1.build = 1; a1.mode = Mode::M1v1; a1.rollback = true;
        Advert a3; a3.build = 1; a3.mode = Mode::M3v3;
        const std::string rv = std::string("rb=1;ver=00000001");
        const std::string s = room_list(5, {
            { 5, "Old", 1, 4, 0, "" },
            { 7, "Rv", 1, 2, 0x40000000u, rv },                       // a rollback rendezvous room: never listed
            { 9, "New", 1, 2, 0, attr_bin(kAdvertAttr, make_advert(a1)) },
            { 8, "Mid", 2, 6, 0, attr_bin(kAdvertAttr, make_advert(a3)) },
            { 6, "Full", 4, 4, 0, "" } });                            // raced full: dropped
        L.apply(parse(s), 0, 2000);
        CHECK(L.has_data() && L.error().empty());
        const std::vector<RoomEntry> all = L.rooms();
        CHECK(all.size() == 3 && all[0].id == 9 && all[1].id == 8 && all[2].id == 5);   // newest first
        CHECK(L.count(Tab::All) == 3 && L.count(Tab::T1v1) == 1 && L.count(Tab::T2v2) == 1 && L.count(Tab::T3v3) == 1);
        CHECK(L.rooms(Tab::T3v3).size() == 1 && L.rooms(Tab::T3v3)[0].host == "Mid" && !L.rooms(Tab::T3v3)[0].rollback);
        CHECK(L.rooms_open() == 4);   // the server's 5, less the rendezvous room
        CHECK(L.newest(2).size() == 2 && L.newest(2)[0].id == 9 && L.newest(10).size() == 3);
        // Quick Play: never the 3v3 room (no rollback); 1v1 / 2v2 rooms with rollback, the fullest first, then the newest
        RoomEntry q;
        CHECK(L.quick_pick(Tab::All, &q) && q.id == 9);                 // 9 (1/2) and 5 (1/4) tie on members: the newest
        CHECK(!L.quick_pick(Tab::T3v3, &q));
        CHECK(L.quick_pick(Tab::T2v2, &q) && q.id == 5);
        RoomList Q(c);
        Q.apply(parse(room_list(3, { { 20, "A", 1, 4, 0, "" }, { 21, "B", 2, 4, 0, "" }, { 22, "C", 3, 4, 0, "" } })), 0, 1);
        CHECK(Q.quick_pick(Tab::All, &q) && q.id == 20);                 // 21 and 22 would make 3 and 4 humans: no rollback at setting 2
        Context c4 = c; c4.max_players_setting = 4; Q.set_context(c4);
        Q.apply(parse(room_list(3, { { 20, "A", 1, 4, 0, "" }, { 21, "B", 2, 4, 0, "" }, { 22, "C", 3, 4, 0, "" } })), 0, 2);
        CHECK(Q.quick_pick(Tab::All, &q) && q.id == 22);
        CHECK(L.updated_text(2500) == "updated just now" && L.updated_text(2000 + 12000) == "updated 12 s ago");
        CHECK(L.updated_text(2000 + 125000) == "updated 2 min ago" && L.updated_text(2000 + 4000000) == "updated over an hour ago");
        CHECK(!L.stale(2000 + 15000) && L.stale(2000 + 15001));
        // pacing: no refresh before kAutoRefreshMs (unless forced), never closer than kMinQueryMs to the last request
        CHECK(!L.query_due(2000 + 4000) && L.query_due(2000 + 4000, true) && L.query_due(1000 + 5000 + 1000));
        L.requested(3000);
        CHECK(!L.query_due(4000, true));
        L.failed("no answer");
        CHECK(!L.query_due(4000, true) && L.query_due(5000, true) && L.error() == "no answer" && L.rooms().size() == 3);   // the old list stays
        // pages: count < total asks for the next page at once, and the list is published only when complete
        RoomList P(c);
        std::vector<R> first, second;
        for (int i = 1; i <= 3; i++) first.push_back({ (uint64_t)i, "A", 1, 4, 0, "" });
        for (int i = 4; i <= 5; i++) second.push_back({ (uint64_t)i, "B", 1, 4, 0, "" });
        second.push_back({ 2, "A", 1, 4, 0, "" });   // shifted by a room that closed: kept once
        P.requested(0);
        P.apply(parse(room_list(6, first)), 0, 100);
        CHECK(!P.has_data() && P.next_start() == 3 && P.query_due(100));
        P.requested(100);
        P.apply(parse(room_list(6, second)), 3, 200);
        CHECK(P.has_data() && P.rooms().size() == 5 && P.rooms()[0].id == 5 && P.next_start() == 0 && P.rooms_open() == 6);
        // an empty answer clears the list
        P.requested(9000);
        P.apply(parse(room_list(0, {})), 0, 9100);
        CHECK(P.has_data() && P.rooms().empty() && P.rooms_open() == 0 && P.count(Tab::T3v3) == 0);
    }
    // ---- ping ----
    {
        CHECK(estimate_ping_ms(30, 40) == 70 && estimate_ping_ms(-1, 40) == -1 && estimate_ping_ms(30, -1) == -1 && estimate_ping_ms(9000, 9000) == 9999);
        CHECK(signal_bars(-1) == 0 && signal_bars(0) == 5 && signal_bars(39) == 5 && signal_bars(40) == 4 && signal_bars(119) == 3 && signal_bars(179) == 2 && signal_bars(180) == 1);
        CHECK(std::string(ping_verdict(60)) == "Good for rollback" && std::string(ping_verdict(-1)) == "Ping shows after you join");
        CHECK(ping_text(70, true) == "~70 ms" && ping_text(70, false) == "70 ms" && ping_text(-1, true) == "-- ms");
    }
    // ---- helpers ----
    CHECK(server_norm(" Play.Example.org:36100 ") == "play.example.org" && server_norm("a:36200") == "a:36200" && server_norm("") == "");
    if (fails) { std::printf("%d failure(s)\n", fails); return 1; }
    std::printf("online_rooms_test: all passed\n");
    return 0;
}
