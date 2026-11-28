// jsp_net_1v1.h -- ENHANCEMENT (test14, online 1 vs 1 on rollback; JSP_ONLINE_1V1=0 turns it off, default on; the host offers it with
// JSP_ONLINE_MODE=1v1, default 2v2): two human fighters, no partners, no COMs, in a Friendly Match room. Pure code (no Windows, no game
// memory): installer/tools/net_1v1_test.cpp runs it on the host; jsp_net_game.cpp carries the agreement on the rollback link and
// jsp_net_native.cpp applies the two writes at the battle builder 0x002EEE90 (its lift hooks jsp_pick_build_enter / _leave).
// The evidence (addresses, lift lines) is in D:\jsp-audit\test14\ONE-VS-ONE.md. Four parts:
//
// 1. The settings. JSP_ONLINE_1V1 (this PC's switch, read once at start by jsp_net_native.cpp, which every link's agreement asks): "0" = off,
//    anything else (unset too) = on. JSP_ONLINE_MODE (the host's choice, read once per link when the rollback link is planned): "1v1" / "1" = 1 vs 1, anything else = 2 vs 2 (the default).
//    host_mode() is what the host offers; lane G's room tag can read it through jsp_online_1v1_room_mode() (1 or 2).
//
// 2. ModeLink: the host decides, every PC applies the same mode at the builder. The host sends its (rev, mode) on the link every kResendMs;
//    the joiner holds the highest rev it got and answers each message with an ack of what it holds (and its own off bit). The host applies
//    1 vs 1 only when the joiner acked the host's CURRENT rev with mode 1v1 and is not off; the joiner applies 1 vs 1 when it holds 1v1 and is
//    not off. Equal at the build because the battle starts only from the host's room ("Go to battle", the host's Cross on the room page) and
//    jsp_net_native.cpp swallows that Cross while block_start(): a 1v1 was offered on this link and the current rev is not acked yet. So at
//    the host's start the joiner holds exactly the host's current rev (it cannot hold a higher one), and both compute the same answer.
//    The ack must also be fresh (one within kFreshMs; the joiner answers every resend): a joiner whose link closed (it then builds 2 vs 2) stops
//    answering, and the host's start is held again within kFreshMs instead of waiting for its own link to notice.
//    After the link closes, a host that offered 1v1 keeps its start blocked kCooldownMs (longer than the handshake's 10 s silence limit), so a
//    joiner whose own link has not noticed the close yet cannot build 1 vs 1 against a 2 vs 2 host. The mode is read once per link: a
//    Fight again / Select character on the same link keeps it; a new room (new link) reads JSP_ONLINE_MODE again.
//    Wire (tag kTag 'O' in front, on the link's settings channel like the 'P' / 'C' menu messages; the handshake's own start with 'J'):
//      [0] kMagic 0xD1 [1] kVersion 1 [2..5] session tag (u32 LE, jspk::session_tag of the plan's session id, never 0) [6..7] rev (u16 LE,
//      >= 1) [8] mode (0 = 2v2, 1 = 1v1) [9] flags: bit 0 ack (joiner -> host), bit 1 off (the sender's JSP_ONLINE_1V1=0), bits 2-7 zero
//      [10] check: XOR of bytes 0..9 with 0x4F. decode() refuses a wrong length, magic, version, mode, reserved bit, check or a zero tag.
//
// 3. prepare_room(): the room write at the builder's ENTRY (R = *(0x0095839C), the host's broadcast, equal on every PC). The builder places
//    team 0's records, then team 1's, at most 2 a team, in record order (lift 0x002EF1FC..0x002EF49C), and always all 4 records: a room record
//    cannot be left out (a team byte other than 0 / 1 is placed in BOTH passes, 0x002EF290). So the room keeps 4 records and gets the layout the
//    world write below needs: exactly 2 human records (COM flag +0x1A 0, member +0x08 non-zero, distinct) and 2 COMs; the lower member id human
//    keeps its team (0 if its byte is not 0 / 1), the other human goes to the other team, and each team gets one COM placed AFTER its human
//    (record index of the human < the COM's), so every human is its team's leader (role 1). Of the two ways to pair the COMs the one with fewer
//    team byte changes wins (a tie: the lower record COM with the lower member id human). Neither way possible (a COM record before both humans,
//    e.g. humans in records 2 and 3): refused, nothing written, the fight is the room's 2 vs 2 on every PC. A record whose team changes gets the
//    new team in its slot team byte R+0x56+i when that byte is 0 / 1, and its +0x10 support = its new team's support (R+0x44 / +0x48), as
//    jspk::roster_apply does. A pure function of R: the same bytes on every PC.
//
// 4. drop_partners(): the world write at the builder's LEAVE. World W = *(*(TOC - 0x7A90)) (0x00030A14): team lists at W+0x30 + 0x18*t
//    (and the copy at W+0x410; 0x00031800 writes both), units at W+0x60 + 0x94*k (and the copy at W+0x440; 0x00031888 writes both), k = 0..5.
//    Team list: +0x04.. four unit indices, -1 = none (the builder: [leader, partner, support, -1]). Unit: +0x08 role (0 none, 1 leader,
//    2 partner, 3 support), +0x0C team, +0x20 driver (2 human, 3 COM), +0x70 net slot (-1 COM), +0x78 member id (u16).
//    For each team: the leader must be a human (role 1, driver 2, net slot >= 0) and the partner a COM (role 2, driver 3, net slot < 0); then
//    the partner is taken out of the list and the list is packed ([leader, support, -1, -1]: the packed form Free Battle's filler 0x0018B00C
//    writes for a padlocked partner slot, and the one 0x00031968 counts: it stops at the first -1), and the partner's unit gets the builder's
//    own unplaced image (unit_blank: role 0). Both copies. Any check failing on either team: nothing is written (a 2 vs 2 with COM partners).
//    The humans' units (net slot, member id) are untouched, so the fighter map (jnf::net_ports) pairs every PC's pad with its own fighter as in
//    2 vs 2 (host-tested). A pure function of W, which the builder makes the same on every PC from the same R.
//
// Also force_versus(): with a Select character / Fight again pair (JSP_ROLLBACK_PICK=1) the host's pick decides the team mode; in 1 vs 1 it is
// VERSUS (one human a team), whatever the host's Teams row said, so the pick roster write (jspf::apply_pair) already gives the 1 + 1 layout.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "jsp_net_pick.h"

// The game glue's calls (jsp_net_game.cpp; inert stubs without the rollback build). 1 / 0 or 1 / 2 as named. Any thread.
#ifdef __cplusplus
extern "C" {
#endif
int jsp_online_1v1_applied(void);      // 1: the coming build is 1 vs 1 (the agreed mode of this link), else 0
int jsp_online_1v1_block_start(void);  // 1: the host's "Go to battle" Cross must wait (1 vs 1 offered and not confirmed yet, or the cooldown)
int jsp_online_1v1_room_mode(void);    // the mode this PC offers when it hosts (lane G's room tag): 1 = 1 vs 1, 2 = 2 vs 2
int jsp_online_1v1_fight_mode(void);   // the coming fight on this link: 1 = 1 vs 1, 2 = 2 vs 2 (the default, also with no link)
#ifdef __cplusplus
}
#endif

namespace jsp1 {

enum Mode : uint8_t { TWO = 0, ONE = 1 };
inline const char* tag_text(Mode m) { return m == ONE ? "1v1" : "2v2"; }      // the room tag's text (lane G)
inline const char* mode_text(Mode m) { return m == ONE ? "1 vs 1" : "2 vs 2"; }

// ---- 1. the settings ----
inline constexpr const char* kSwitchKey = "JSP_ONLINE_1V1";
inline constexpr const char* kModeKey = "JSP_ONLINE_MODE";
inline bool switch_on(const char* v) { return !(v && v[0] == '0' && !v[1]); }
inline Mode mode_from(const char* v)
{
    if (!v) return TWO;
    if (v[0] == '1' && !v[1]) return ONE;
    return (v[0] == '1' && (v[1] == 'v' || v[1] == 'V') && v[2] == '1' && !v[3]) ? ONE : TWO;
}
inline Mode host_mode(const char* sw, const char* mode) { return switch_on(sw) ? mode_from(mode) : TWO; }

// ---- 2. the agreement ----
inline constexpr uint8_t kTag = 'O';
inline constexpr uint8_t kMagic = 0xD1, kVersion = 1;
inline constexpr size_t kMsgLen = 11;
inline constexpr uint8_t kFlagAck = 1, kFlagOff = 2;
inline constexpr uint64_t kResendMs = 500, kCooldownMs = 12000, kFreshMs = 2000;
static_assert(kTag != 'P' && kTag != 'C' && kTag != 'J', "the link's other first bytes (menu 'P' / 'C', handshake 'J')");

struct Msg { uint32_t session = 0; uint16_t rev = 0; Mode mode = TWO; bool ack = false, off = false; };

inline void encode(const Msg& m, uint8_t out[kMsgLen])
{
    out[0] = kMagic; out[1] = kVersion;
    for (int i = 0; i < 4; i++) out[2 + i] = (uint8_t)(m.session >> (8 * i));
    out[6] = (uint8_t)m.rev; out[7] = (uint8_t)(m.rev >> 8);
    out[8] = (uint8_t)m.mode;
    out[9] = (uint8_t)((m.ack ? kFlagAck : 0) | (m.off ? kFlagOff : 0));
    uint8_t x = 0x4F; for (size_t i = 0; i < kMsgLen - 1; i++) x ^= out[i];
    out[10] = x;
}
inline bool decode(const uint8_t* p, size_t n, Msg* m)
{
    if (!p || !m || n != kMsgLen || p[0] != kMagic || p[1] != kVersion || p[8] > 1 || (p[9] & 0xFC)) return false;
    uint8_t x = 0x4F; for (size_t i = 0; i < kMsgLen - 1; i++) x ^= p[i];
    if (x != p[10]) return false;
    Msg r;
    r.session = (uint32_t)p[2] | (uint32_t)p[3] << 8 | (uint32_t)p[4] << 16 | (uint32_t)p[5] << 24;
    r.rev = (uint16_t)(p[6] | p[7] << 8);
    if (!r.session || !r.rev) return false;
    r.mode = (Mode)p[8]; r.ack = (p[9] & kFlagAck) != 0; r.off = (p[9] & kFlagOff) != 0;
    *m = r;
    return true;
}

class ModeLink {
public:
    // A new link (the plan is known). session = jspk::session_tag(plan session id), never 0; self_on = this PC's JSP_ONLINE_1V1.
    // The host starts at rev 1 with 2 vs 2 (set_choice right after gives the setting). The cooldown of an older link is kept.
    void open(uint32_t session, bool host, bool self_on, uint64_t now)
    {
        open_ = session != 0; session_ = session; host_ = host; self_on_ = self_on;
        choice_ = TWO; rev_ = 1; acked_rev_ = 0; acked_mode_ = TWO; peer_off_ = false; ever_one_ = false;
        held_rev_ = 0; held_mode_ = TWO; dirty_ = true; next_ = now; acks_ = 0; ack_ms_ = 0;
    }
    // The link is gone. A host that offered 1 vs 1 on it blocks its start until now + kCooldownMs (cool_until()).
    void close(uint64_t now)
    {
        if (open_ && host_ && ever_one_) cool_until_ = now + kCooldownMs;
        open_ = false; held_rev_ = 0; held_mode_ = TWO; acked_rev_ = 0; ever_one_ = false;
    }
    bool is_open() const { return open_; }
    bool host() const { return host_; }
    // Host: the mode to offer (with this PC's switch off always 2 vs 2). A change is a new rev, sent at once.
    void set_choice(Mode m)
    {
        if (!open_ || !host_) return;
        if (!self_on_) m = TWO;
        if (m == choice_) return;
        choice_ = m; rev_++; dirty_ = true;
        if (m == ONE) ever_one_ = true;
    }
    // A message from the other PC. true = it belongs to this link (and this role).
    bool receive(const Msg& m, uint64_t now)
    {
        if (!open_ || m.session != session_) return false;
        if (host_) {
            if (!m.ack || m.rev > rev_) return false;   // only the joiner's acks, never of a rev not sent
            if (m.rev >= acked_rev_) { acked_rev_ = m.rev; acked_mode_ = m.mode; peer_off_ = m.off; }
            acks_++; ack_ms_ = now;
            return true;
        }
        if (m.ack) return false;
        if (m.rev > held_rev_) { held_rev_ = m.rev; held_mode_ = m.mode; }
        dirty_ = true;   // every host message gets an ack of what is held (an ack may have been lost)
        return true;
    }
    bool receive_bytes(const uint8_t* d, size_t n, uint64_t now) { Msg m; return decode(d, n, &m) && receive(m, now); }
    // The message to send now, if any. Host: at once after a change, else every kResendMs. Joiner: one ack per host message.
    bool take(uint64_t now, Msg* out)
    {
        if (!open_) return false;
        if (host_) {
            if (!dirty_ && now < next_) return false;
            dirty_ = false; next_ = now + kResendMs;
            Msg m; m.session = session_; m.rev = rev_; m.mode = choice_; m.off = !self_on_;
            *out = m;
            return true;
        }
        if (!dirty_ || !held_rev_) return false;
        dirty_ = false;
        Msg m; m.session = session_; m.rev = held_rev_; m.mode = held_mode_; m.ack = true; m.off = !self_on_;
        *out = m;
        return true;
    }
    // The mode this PC builds now.
    Mode applied() const
    {
        if (!open_ || !self_on_) return TWO;
        if (host_) return choice_ == ONE && acked_rev_ == rev_ && acked_mode_ == ONE && !peer_off_ ? ONE : TWO;
        return held_rev_ && held_mode_ == ONE ? ONE : TWO;
    }
    // Host: the start must wait (1 vs 1 offered on this link and the current rev not acked yet or no ack for kFreshMs, or the cooldown of a closed link).
    bool block_start(uint64_t now) const
    {
        if (now < cool_until_) return true;
        return open_ && host_ && ever_one_ && (acked_rev_ != rev_ || now > ack_ms_ + kFreshMs);
    }
    uint64_t cool_until() const { return cool_until_; }
    Mode choice() const { return choice_; }
    uint16_t rev() const { return rev_; }
    uint16_t acked_rev() const { return acked_rev_; }
    bool peer_off() const { return peer_off_; }
    bool self_on() const { return self_on_; }
    uint16_t held_rev() const { return held_rev_; }
    Mode held_mode() const { return held_mode_; }
    uint32_t acks() const { return acks_; }

private:
    bool open_ = false, host_ = false, self_on_ = true, peer_off_ = false, ever_one_ = false, dirty_ = false;
    uint32_t session_ = 0, acks_ = 0;
    Mode choice_ = TWO, acked_mode_ = TWO, held_mode_ = TWO;
    uint16_t rev_ = 1, acked_rev_ = 0, held_rev_ = 0;
    uint64_t next_ = 0, cool_until_ = 0, ack_ms_ = 0;
};

// ---- the pick pair: 1 vs 1 is always VERSUS (the host's pick decides jspk::agreed_mode) ----
inline void force_versus(jspk::Pick* by_player) { by_player[0].mode = jspk::VERSUS; by_player[0].room = false; }

// ---- 3. the room write (builder entry) ----
enum class Prep : uint8_t { Ok = 0, NotTwoHumans, NoOrder };
inline const char* prep_text(Prep p)
{
    switch (p) {
    case Prep::Ok: return "ok";
    case Prep::NotTwoHumans: return "the room does not hold exactly 2 human records (distinct member ids) and 2 COMs";
    case Prep::NoOrder: return "no layout puts each human before its COM partner in record order (a COM record lies before both humans)";
    }
    return "?";
}
struct PrepInfo { int human[2] = { -1, -1 }; int com_with[2] = { -1, -1 }; uint8_t team[2] = { 0, 1 }; int moved = 0; };

inline Prep prepare_room(uint8_t img[jspk::kRoomSize], PrepInfo* info = nullptr)
{
    const jspk::Roster in = jspk::roster_read(img);
    int hum[4], nh = 0, com[4], nc = 0;
    for (int i = 0; i < 4; i++) {
        if (in.rec[i].com()) com[nc++] = i;
        else hum[nh++] = i;
    }
    if (nh != 2 || nc != 2) return Prep::NotTwoHumans;
    const uint16_t m0 = in.rec[hum[0]].member(), m1 = in.rec[hum[1]].member();
    if (!m0 || !m1 || m0 == m1) return Prep::NotTwoHumans;
    if (m1 < m0) { const int t = hum[0]; hum[0] = hum[1]; hum[1] = t; }   // member-id order
    const uint8_t ta = in.rec[hum[0]].team() <= 1 ? in.rec[hum[0]].team() : 0, tb = (uint8_t)(ta ^ 1);
    // way 0: the lower record COM joins the lower member id human; way 1: the other way round
    int best = -1, best_moves = 99;
    for (int way = 0; way < 2; way++) {
        const int ca = com[way], cb = com[way ^ 1];
        if (!(hum[0] < ca && hum[1] < cb)) continue;
        const int moves = (in.rec[hum[0]].team() != ta) + (in.rec[hum[1]].team() != tb) + (in.rec[ca].team() != ta) + (in.rec[cb].team() != tb);
        if (moves < best_moves) { best = way; best_moves = moves; }
    }
    if (best < 0) return Prep::NoOrder;
    jspk::Roster r = in;
    const int ca = com[best], cb = com[best ^ 1];
    r.rec[hum[0]].set_team(ta); r.rec[ca].set_team(ta);
    r.rec[hum[1]].set_team(tb); r.rec[cb].set_team(tb);
    int moved = 0;
    for (int i = 0; i < 4; i++) {
        if (r.rec[i].team() == in.rec[i].team()) continue;
        moved++;
        if (in.slot_team[i] <= 1) r.slot_team[i] = r.rec[i].team();
        r.rec[i].set_support((uint16_t)r.team_support[r.rec[i].team()]);
    }
    jspk::roster_write(r, img);
    if (info) { info->human[0] = hum[0]; info->human[1] = hum[1]; info->com_with[0] = ca; info->com_with[1] = cb; info->team[0] = ta; info->team[1] = tb; info->moved = moved; }
    return Prep::Ok;
}

// ---- 4. the world write (builder leave) ----
inline constexpr uint32_t kWTeams = 0x30, kWTeams2 = 0x410, kTeamSize = 0x18, kTeamList = 0x04, kTeamSlots = 4;
inline constexpr uint32_t kWUnits = 0x60, kWUnits2 = 0x440, kUnitSize = 0x94, kUnits = 6;
inline constexpr uint32_t kWorldSpan = kWUnits2 + kUnits * kUnitSize;   // the bytes of W the write reads (0x7B8)
inline constexpr uint32_t kURole = 0x08, kUTeam = 0x0C, kUDriver = 0x20, kUNet = 0x70, kUMember = 0x78;
inline constexpr uint32_t kRoleNone = 0, kRoleLeader = 1, kRolePartner = 2, kRoleSupport = 3, kDriverHuman = 2, kDriverCom = 3;
static_assert(kWTeams + 2 * kTeamSize <= kWUnits && kWTeams2 + 2 * kTeamSize <= kWUnits2 && kWUnits + kUnits * kUnitSize <= kWTeams2, "the W layout");

inline uint32_t w_be32(const uint8_t* p) { return jspk::be32(p); }
inline int32_t w_s32(const uint8_t* p) { return (int32_t)jspk::be32(p); }
inline void w_put32(uint8_t* p, uint32_t v) { jspk::put_be32(p, v); }

// The builder's own image of a unit it did not place (0x002EF100..0x002EF18C; the same as the world reset 0x000310B4). Bytes the builder
// does not write there (+0x7A..+0x93) are left as they are.
inline void unit_blank(uint8_t* u)
{
    u[0] = 0; u[1] = 0; u[2] = 0; u[3] = 0;
    w_put32(u + 0x04, 1); w_put32(u + 0x08, 0); w_put32(u + 0x0C, 0xFFFFFFFFu); w_put32(u + 0x10, 0); w_put32(u + 0x14, 8);
    w_put32(u + 0x18, 0xFFFFFFFFu); w_put32(u + 0x1C, 0); w_put32(u + 0x20, 1); w_put32(u + 0x24, 1);
    for (uint32_t i = 0; i < 10; i++) w_put32(u + 0x28 + 4 * i, 0xFFFFFFFFu);
    w_put32(u + 0x50, 1); w_put32(u + 0x54, 1); w_put32(u + 0x58, 0); w_put32(u + 0x5C, 0); w_put32(u + 0x60, 0x64); w_put32(u + 0x64, 0x3E8);
    w_put32(u + 0x68, 0); w_put32(u + 0x6C, 0); w_put32(u + 0x70, 0xFFFFFFFFu); w_put32(u + 0x74, 0);
    u[0x78] = 0; u[0x79] = 0;
}

enum class Drop : uint8_t { Ok = 0, Already, BadLayout };
inline const char* drop_text(Drop d) { return d == Drop::Ok ? "ok" : d == Drop::Already ? "already 1 vs 1 (nothing to drop)" : "the world is not the 2 vs 2 layout this write expects"; }
struct DropInfo { int leader[2] = { -1, -1 }; int dropped[2] = { -1, -1 }; const char* why = ""; };

inline Drop drop_partners(uint8_t* w, DropInfo* info = nullptr)
{
    DropInfo di;
    auto bad = [&](const char* why) { di.why = why; if (info) *info = di; return Drop::BadLayout; };
    auto unit = [&](int k) { return w + kWUnits + kUnitSize * (uint32_t)k; };
    int32_t list[2][kTeamSlots];
    bool any = false;
    for (uint32_t t = 0; t < 2; t++) {
        const uint8_t* a = w + kWTeams + kTeamSize * t;
        if (std::memcmp(a, w + kWTeams2 + kTeamSize * t, kTeamSize)) return bad("the two copies of a team list differ");
        for (uint32_t j = 0; j < kTeamSlots; j++) list[t][j] = w_s32(a + kTeamList + 4 * j);
        const int32_t L = list[t][0];
        if (L < 0 || L > 3) return bad("a team has no fighter as its first unit");
        const uint8_t* lu = unit(L);
        if (w_be32(lu + kURole) != kRoleLeader || w_be32(lu + kUTeam) != t || w_be32(lu + kUDriver) != kDriverHuman || w_s32(lu + kUNet) < 0)
            return bad("a team's leader is not a human fighter of that team");
        di.leader[t] = L;
        const int32_t P = list[t][1];
        int first_rest = 1;
        if (P >= 0 && P <= 3) {
            const uint8_t* pu = unit(P);
            if (w_be32(pu + kURole) != kRolePartner || w_be32(pu + kUTeam) != t || w_be32(pu + kUDriver) != kDriverCom || w_s32(pu + kUNet) >= 0)
                return bad("a team's partner is not a COM of that team");
            if (std::memcmp(pu, w + kWUnits2 + kUnitSize * (uint32_t)P, kUnitSize)) return bad("the two copies of a partner unit differ");
            di.dropped[t] = P; any = true; first_rest = 2;
        }
        for (uint32_t j = (uint32_t)first_rest; j < kTeamSlots; j++) {   // the rest: supports, then -1
            const int32_t s = list[t][j];
            if (s < 0) { for (uint32_t k = j; k < kTeamSlots; k++) if (list[t][k] >= 0) return bad("a team list has a gap"); break; }
            if (s > (int32_t)kUnits - 1 || w_be32(unit(s) + kURole) != kRoleSupport) return bad("a team list holds more than a leader, a partner and supports");
        }
    }
    if (!any) { if (info) *info = di; return Drop::Already; }
    for (uint32_t t = 0; t < 2; t++) {
        if (di.dropped[t] < 0) continue;
        int32_t packed[kTeamSlots]; uint32_t n = 0;
        for (uint32_t j = 0; j < kTeamSlots; j++) if (list[t][j] >= 0 && list[t][j] != di.dropped[t]) packed[n++] = list[t][j];
        while (n < kTeamSlots) packed[n++] = -1;
        for (uint32_t base : { kWTeams, kWTeams2 })
            for (uint32_t j = 0; j < kTeamSlots; j++) w_put32(w + base + kTeamSize * t + kTeamList + 4 * j, (uint32_t)packed[j]);
        unit_blank(w + kWUnits + kUnitSize * (uint32_t)di.dropped[t]);
        unit_blank(w + kWUnits2 + kUnitSize * (uint32_t)di.dropped[t]);
    }
    if (info) *info = di;
    return Drop::Ok;
}

}  // namespace jsp1
