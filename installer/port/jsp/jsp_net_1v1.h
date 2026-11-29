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
// 2. The agreement, per FIGHT (review REVIEW-1V1.md 1, 2). The host decides; every PC builds the mode it LATCHED for that fight, and a rollback
//    match whose two PCs built different fights is refused on both before it starts.
//    ModeLink (one per rollback link): the host sends its (rev, mode) every kResendMs; the joiner holds the highest rev and acks every message
//    (with its own off bit). Host: 1 vs 1 = the joiner acked the host's CURRENT rev with 1v1 and is not off. Joiner: 1 vs 1 = it holds 1v1, is
//    not off, and the host's last message is at most kHoldMs old (it expires whether or not its own link is still open). After a close both
//    keep the last agreed mode for kHoldMs (the joiner: kHoldMs after the host's last message), also across a new link's open.
//    The host's start ("Go to battle", its Cross on the room page) waits while block_start(): 1 vs 1 offered on this link and the current rev
//    not acked or no ack for kFreshMs; kCooldownMs (> kHoldMs + margin) after such a link closed; and (glue) while a link that will offer 1 vs 1
//    is still being planned. After kGiveUpMs of waiting (BlockTimer) the glue closes the link and the room plays 2 vs 2.
//    FightLatch: the host latches the mode at the Cross that passes the gate, the joiner at its last room-page frame before the loading; the
//    builder uses the latch, so a close between the start and the build changes nothing. Why equal: at a passing Cross the ack is fresh, so
//    the joiner heard the host within kFreshMs plus one trip and still holds 1v1 for kHoldMs from then, long enough to reach its last room frame
//    (the host's start arrives one trip later); a close on either side keeps the mode kHoldMs; a host whose link closed cannot start for
//    kCooldownMs, by when the joiner's hold has expired; a host still planning a 1 vs 1 link cannot start at all.
//    Required check (start_check): every PC reports what it BUILT ("built" message, match k) and at the rollback session start compares its
//    own build with the other PC's report of the same match: different, or a 1 vs 1 build without the other PC's report, refuses the rollback
//    match (the handshake Cancel tells the other PC, which refuses too). A 2 vs 2 build without a report starts as before (the defaults path).
//    Wire (tag kTag 'O' in front, on the link's settings channel like the 'P' / 'C' menu messages; the handshake's own start with 'J'):
//      offer / ack (kMsgLen 11): [0] kMagic 0xD1 [1] kVersion 1 [2..5] session tag (u32 LE, jspk::session_tag of the plan's session id, never 0)
//      [6..7] rev (u16 LE, >= 1) [8] mode (0 = 2v2, 1 = 1v1) [9] flags: bit 0 ack (joiner -> host), bit 1 off (the sender's JSP_ONLINE_1V1=0),
//      bits 2-7 zero [10] check: XOR of bytes 0..9 with 0x4F.
//      built (kReportLen 12): [0] kReportMagic 0xD2 [1] kVersion 1 [2..5] session tag [6..9] match k (u32 LE) [10] mode [11] check: XOR of
//      bytes 0..10 with 0x52. Both refuse a wrong length, magic, version, mode, reserved bit, check or a zero tag.
//    The mode is read once per link: a Fight again / Select character on the same link keeps it; a new room (new link) reads JSP_ONLINE_MODE again.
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
// VERSUS (one human a team), whatever the host's Teams row said (an OVERRIDE: a Together or room-teams choice does not count in 1 vs 1, and
// the picker's Teams text is not changed), so the pick roster write (jspf::apply_pair) already gives the 1 + 1 layout. The room write's own
// team changes are undone in R once the fight is over (jsp_net_native.cpp one_restore), so a later 2 vs 2 round starts from the room's teams.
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
int jsp_online_1v1_applied(void);      // 1: this PC would build 1 vs 1 now (lock-free mirror of the link's agreement; the builder uses its fight latch)
int jsp_online_1v1_block_start(void);  // 1: the host's "Go to battle" Cross must wait (not confirmed yet, a 1 vs 1 link still planning, or the cooldown)
int jsp_online_1v1_block_kind(void);   // FIX (review 2, 1): 0 no block, 1 only the open link's own wait (both links open: the start check
                                       // catches a mismatch), 2 a hard block (the cooldown after a 1 vs 1 link closed, or a 1 vs 1 link still planning)
int jsp_online_1v1_gate_live(void);    // FIX (review L3): 1 = in a native room with a 1 vs 1 link open or planned (the pre-plan block, the plan, an open link offering 1 vs 1)
int jsp_online_1v1_role(void);         // 0 no 2-player native link, 1 host, 2 joiner
int jsp_online_1v1_room_mode(void);    // the mode this PC offers as host (lane G / L's room tag): the open link's fixed offer, else JSP_ONLINE_MODE; 1 or 2
int jsp_online_1v1_fight_mode(void);   // 1 = this PC would build 1 vs 1 now, 2 = 2 vs 2 (the default, also with no link)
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
inline constexpr uint8_t kMagic = 0xD1, kReportMagic = 0xD2, kVersion = 1;
inline constexpr size_t kMsgLen = 11, kReportLen = 12;
inline constexpr uint8_t kFlagAck = 1, kFlagOff = 2;
inline constexpr uint64_t kResendMs = 500;     // the host's offer, and every PC's built report
inline constexpr uint64_t kFreshMs = 2000;     // the host's start needs an ack this recent
inline constexpr uint64_t kHoldMs = 5000;      // J: the joiner's 1v1 after the host's last message; both PCs' agreed mode after a close
inline constexpr uint64_t kCooldownMs = kHoldMs + 4000;   // a host that offered 1v1 cannot start this long after its link closed
inline constexpr uint64_t kGiveUpMs = 15000;   // the start waited this long: the glue closes the link, the room plays 2 vs 2
inline constexpr uint64_t kLatchMs = 10000;    // the host's Cross latch counts when its last room frame came at most this long after it
inline constexpr uint64_t kAckLateMs = kResendMs;   // J: an offer is acked only this soon after it came (FIX review 2: not after a quiet match)
static_assert(kTag != 'P' && kTag != 'C' && kTag != 'J', "the link's other first bytes (menu 'P' / 'C', handshake 'J')");
static_assert(kCooldownMs >= kHoldMs + 3000, "the cooldown outlasts the joiner's hold with a margin");
static_assert(kFreshMs + kAckLateMs + 2000 <= kHoldMs, "a fresh ack leaves the joiner's hold 2 s for the start's trips");

struct Msg { uint32_t session = 0; uint16_t rev = 0; Mode mode = TWO; bool ack = false, off = false; };
struct Report { uint32_t session = 0; uint32_t match = 0; Mode mode = TWO; };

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
inline void encode_report(const Report& m, uint8_t out[kReportLen])
{
    out[0] = kReportMagic; out[1] = kVersion;
    for (int i = 0; i < 4; i++) { out[2 + i] = (uint8_t)(m.session >> (8 * i)); out[6 + i] = (uint8_t)(m.match >> (8 * i)); }
    out[10] = (uint8_t)m.mode;
    uint8_t x = 0x52; for (size_t i = 0; i < kReportLen - 1; i++) x ^= out[i];
    out[11] = x;
}
inline bool decode_report(const uint8_t* p, size_t n, Report* m)
{
    if (!p || !m || n != kReportLen || p[0] != kReportMagic || p[1] != kVersion || p[10] > 1) return false;
    uint8_t x = 0x52; for (size_t i = 0; i < kReportLen - 1; i++) x ^= p[i];
    if (x != p[11]) return false;
    Report r;
    for (int i = 0; i < 4; i++) { r.session |= (uint32_t)p[2 + i] << (8 * i); r.match |= (uint32_t)p[6 + i] << (8 * i); }
    if (!r.session) return false;
    r.mode = (Mode)p[10];
    *m = r;
    return true;
}

class ModeLink {
public:
    // A new link (the plan is known). session = jspk::session_tag(plan session id), never 0; self_on = this PC's JSP_ONLINE_1V1.
    // The host starts at rev 1 with 2 vs 2 (set_choice right after gives the link's offer). The cooldown and the kept mode of an older link stay.
    void open(uint32_t session, bool host, bool self_on, uint64_t now)
    {
        open_ = session != 0; session_ = session; host_ = host; self_on_ = self_on;
        choice_ = TWO; rev_ = 1; acked_rev_ = 0; acked_mode_ = TWO; peer_off_ = false; ever_one_ = false;
        held_rev_ = 0; held_mode_ = TWO; dirty_ = true; next_ = now; acks_ = 0; ack_ms_ = 0; offer_ms_ = 0;
        own_ok_ = false; own_ = Report(); peer_ok_ = false; peer_ = Report(); rep_next_ = now; started_ = false;
    }
    // The link is gone. Both keep the agreed mode for kHoldMs (the joiner: from the host's last message); a host that offered 1 vs 1 on it
    // cannot start until now + kCooldownMs.
    void close(uint64_t now)
    {
        if (!open_) return;
        const Mode a = applied(now);
        keep_mode_ = a;
        keep_until_ = a == ONE ? (host_ ? now + kHoldMs : offer_ms_ + kHoldMs) : 0;
        if (host_ && ever_one_ && now + kCooldownMs > cool_until_) cool_until_ = now + kCooldownMs;
        open_ = false; ever_one_ = false; own_ok_ = peer_ok_ = false;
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
        offer_ms_ = now;
        dirty_ = true;   // every host message gets an ack of what is held (an ack may have been lost)
        return true;
    }
    bool receive_bytes(const uint8_t* d, size_t n, uint64_t now) { Msg m; return decode(d, n, &m) && receive(m, now); }
    // The message to send now, if any. Host: at once after a change, else every kResendMs (FIX review 2, 4: a 2 vs 2 offer only until its
    // first ack; the joiner's 2 vs 2 never expires). Joiner: one ack per host message.
    bool take(uint64_t now, Msg* out)
    {
        if (!open_) return false;
        if (host_) {
            if (!dirty_ && (now < next_ || (choice_ == TWO && acked_rev_ == rev_))) return false;
            dirty_ = false; next_ = now + kResendMs;
            Msg m; m.session = session_; m.rev = rev_; m.mode = choice_; m.off = !self_on_;
            *out = m;
            return true;
        }
        if (!dirty_ || !held_rev_) return false;
        dirty_ = false;
        // FIX (review 2, found by the sim): an ack held back (a rollback match sends nothing) is dropped once the offer is kAckLateMs old: the
        // host's fresh ack must mean the joiner's hold is fresh too (the host sends the offer again)
        if (now >= offer_ms_ + kAckLateMs) return false;
        Msg m; m.session = session_; m.rev = held_rev_; m.mode = held_mode_; m.ack = true; m.off = !self_on_;
        *out = m;
        return true;
    }
    // The mode this PC would build now (the latch takes it at the start, see FightLatch).
    // FIX (review 2, 1 and 3): an open link answers alone, never with an older link's keep (the host with no ack yet: 2 vs 2); the host's 1 vs 1
    // needs an ack at most kHoldMs old (the joiner's own hold), so a room-frame latch long after the last ack is 2 vs 2 on both PCs.
    Mode applied(uint64_t now) const
    {
        if (open_) {
            if (!self_on_) return TWO;
            if (host_) return choice_ == ONE && acked_rev_ && acked_rev_ == rev_ && acked_mode_ == ONE && !peer_off_ && now <= ack_ms_ + kHoldMs ? ONE : TWO;
            return held_rev_ && held_mode_ == ONE && now < offer_ms_ + kHoldMs ? ONE : TWO;
        }
        return now < keep_until_ ? keep_mode_ : TWO;
    }
    // When a 1 vs 1 of applied(now) ends by itself (0: it is 2 vs 2): for the lock-free mirror of the glue (1 vs 1 while now < this).
    uint64_t applied_until(uint64_t now) const
    {
        if (applied(now) != ONE) return 0;
        if (open_) return host_ ? ack_ms_ + kHoldMs + 1 : offer_ms_ + kHoldMs;
        return keep_until_;
    }
    // Host: the start must wait (1 vs 1 offered on this link and the current rev not acked or no ack for kFreshMs, or the cooldown).
    bool block_start(uint64_t now) const { return now < cool_until_ || link_block(now); }
    // The part of the block the link itself causes (not the cooldown): what the give-up timer watches.
    bool link_block(uint64_t now) const { return open_ && host_ && ever_one_ && (acked_rev_ != rev_ || now > ack_ms_ + kFreshMs); }
    // FIX (review 2, 1): the cooldown alone (no link to check a fight against): the start gate holds every Cross then.
    bool hard_block(uint64_t now) const { return now < cool_until_; }
    // ---- the built reports (both roles) ----
    // FIX (review 2, 4): a report is sent (every kResendMs) only from its build to this PC's next session start (mark_started), never in a fight.
    void set_built(uint32_t match, Mode m, uint64_t now) { if (!open_) return; own_ok_ = true; started_ = false; own_.session = session_; own_.match = match; own_.mode = m; rep_next_ = now; }
    bool take_report(uint64_t now, Report* out)
    {
        if (!open_ || !own_ok_ || started_ || now < rep_next_) return false;
        rep_next_ = now + kResendMs; *out = own_;
        return true;
    }
    // FIX (review 2, 2): match k was armed. A build no session start has used yet belongs to that match (the builder can run before the arm:
    // the pick's quick READY), so it is relabelled and sent again at once. true = relabelled.
    bool relabel(uint32_t match, uint64_t now)
    {
        if (!open_ || !own_ok_ || started_ || own_.match == match) return false;
        own_.match = match; rep_next_ = now;
        return true;
    }
    // This PC's session start ran its check (started or refused): the report's job is done.
    void mark_started() { started_ = true; }
    bool report_pending() const { return open_ && own_ok_ && !started_; }
    bool receive_report(const Report& r)
    {
        if (!open_ || r.session != session_) return false;
        if (!peer_ok_ || r.match >= peer_.match) { peer_ = r; peer_ok_ = true; }
        return true;
    }
    bool receive_report_bytes(const uint8_t* d, size_t n) { Report r; return decode_report(d, n, &r) && receive_report(r); }
    // The other PC's build of match k, if reported.
    bool peer_built(uint32_t match, Mode* m) const { if (!open_ || !peer_ok_ || peer_.match != match) return false; *m = peer_.mode; return true; }
    bool own_built(uint32_t match, Mode* m) const { if (!open_ || !own_ok_ || own_.match != match) return false; *m = own_.mode; return true; }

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
    Mode choice_ = TWO, acked_mode_ = TWO, held_mode_ = TWO, keep_mode_ = TWO;
    uint16_t rev_ = 1, acked_rev_ = 0, held_rev_ = 0;
    uint64_t next_ = 0, cool_until_ = 0, ack_ms_ = 0, offer_ms_ = 0, keep_until_ = 0, rep_next_ = 0;
    bool own_ok_ = false, peer_ok_ = false, started_ = false;
    Report own_, peer_;
};

// The latch of one fight. cross(): the host's Cross that passed the gate (the start); room(): every room-page frame (the joiner's last one
// before the loading is its latch). take() at the builder: the host's Cross latch when its last room frame came at most kLatchMs after it,
// else the last room-frame latch, else `now_mode`; then the latch is cleared for the next fight.
class FightLatch {
public:
    void cross(Mode m, uint64_t now) { cross_ = m; cross_ms_ = now; has_cross_ = true; }
    void room(Mode m, uint64_t now) { room_ = m; room_ms_ = now; has_room_ = true; }
    Mode take(bool host, Mode now_mode)
    {
        const Mode r = pending(host, now_mode);
        has_cross_ = has_room_ = false;
        last_ = r; has_last_ = true;
        return r;
    }
    // FIX (review 2, 5): this fight's mode without taking it: what take() would give while a latch is pending (in the loading scene before the
    // builder), else what the last take() gave (after it), else `now_mode`. The loading-scene pick write uses it, never the live mode.
    Mode fight(bool host, Mode now_mode) const
    {
        if (has_cross_ || has_room_) return pending(host, now_mode);
        return has_last_ ? last_ : now_mode;
    }
private:
    Mode pending(bool host, Mode now_mode) const
    {
        if (host && has_cross_ && (!has_room_ || room_ms_ <= cross_ms_ + kLatchMs)) return cross_;
        if (has_room_) return room_;
        return now_mode;
    }
    Mode cross_ = TWO, room_ = TWO, last_ = TWO;
    uint64_t cross_ms_ = 0, room_ms_ = 0;
    bool has_cross_ = false, has_room_ = false, has_last_ = false;
};

// The required check at the rollback session start: nullptr = start, else the refusal's text (it starts with "Rollback off", shown as it is).
inline const char* start_check(Mode own, bool have_peer, Mode peer)
{
    if (have_peer && own != peer)
        return own == ONE ? "Rollback off: this PC built a 1 vs 1 fight and the other PC a 2 vs 2 one. The fight cannot run on rollback."
                          : "Rollback off: this PC built a 2 vs 2 fight and the other PC a 1 vs 1 one. The fight cannot run on rollback.";
    if (!have_peer && own == ONE) return "Rollback off: this PC built a 1 vs 1 fight and the other PC did not confirm its own. The fight cannot run on rollback.";
    return nullptr;
}

// The host's wait: true once `blocking` held kGiveUpMs in a row (then the glue gives 1 vs 1 up for the room and closes the link).
struct BlockTimer {
    uint64_t since = 0; bool on = false;
    bool step(bool blocking, uint64_t now)
    {
        if (!blocking) { on = false; return false; }
        if (!on) { on = true; since = now; }
        if (now - since < kGiveUpMs) return false;
        on = false;
        return true;
    }
};

// ---- FIX (test14 field, "1 vs 1 can't be done"): the start gate's page, its scope and the block before the link is planned ----
// The gate held Cross only while 0x00290FF4 ran (UNPROVEN): in the in-game run t14-3a (JSP_NATIVE_TRACE=1, about 1,870 distinct indirect-call targets
// logged per PC, three room visits) 0x00290FF4 never ran as an indirect call on either PC, so the gate never held anything: a host's "Go to battle"
// before the other PC's answer started a 2 vs 2 (or a mismatch: host 2 vs 2, joiner 1 vs 1, refused by start_check). The run passed only because its
// scripted Cross came 0.1 s after the answer. The gate now also takes the room scene's own update 0x00292090 (vtable 0x008808D0), seen every frame
// in the room on both PCs in that run (0x00290FF4 is kept in case it runs in another flow). Cost: while a block holds, a Cross in the room's boxes
// waits too (FIX review M1: no longer; jsp1::StartGate lets the Battle settings page and the Leave box through in every block).
inline constexpr uint32_t kGateRoomScene = 0x00292090u, kGateMainPage = 0x00290FF4u;
inline bool gate_page(uint32_t target) { return target == kGateRoomScene || target == kGateMainPage; }
// The room scene also runs on the Friendly Match menu (before any room): the gate holds only while this PC is in a native room.
// 0 none, 1 the open link's own wait (the Circle exemption applies), 2 a hard block (a link still planning, the pre-plan block, the cooldown).
inline int block_kind(bool in_room, bool plan_block, bool pre_block, bool cool, bool link_block)
{
    if (!in_room) return 0;
    if (plan_block || pre_block || cool) return 2;
    return link_block ? 1 : 0;
}
// The host's start before its link is planned (conn_open sets the plan block only once the room settled and the link opens; a Cross in between
// passed): this PC owns a native room of 2 rollback players that will get a link, it is not given up, and it offers 1 vs 1.
struct PreOpen {
    bool link_open = false;     // a native link is open (its own blocks apply)
    bool phase_off = true;      // no other (lobby API) link
    bool in_room = false;       // in a native room now
    bool owner = false;         // this PC owns it (hosts its link)
    int want = 0;               // the rollback players the room makes (jsp4::link_players)
    bool link_allowed = true;   // jrk::Policy::link (a ranked room with rollback off gets no link)
    bool given_up = false;      // the native pairing gave this room up
    bool one_given_up = false;  // the 1 vs 1 give-up of this room (it plays 2 vs 2)
    Mode offer = TWO;           // what this PC offers now (JSP_ONLINE_1V1 / JSP_ONLINE_MODE)
};
inline bool pre_block(const PreOpen& p)
{
    return !p.link_open && p.phase_off && p.in_room && p.owner && p.want == 2 && p.link_allowed && !p.given_up && !p.one_given_up && p.offer == ONE;
}

// ---- FIX (test14 review M1): the start gate's decision on one port-0 pad read (the pad thread; jsp_net_native.cpp one_gate_pad runs it) ----
// The gate's page is the whole room scene, so the room's boxes run under it too. While a block holds:
//  - the Battle settings page (its own updates, jsps::kPageTg, ran in the last kBoxMs: short, so a "Go to battle" right after its Back is
//    still held): its Cross passes and is no start attempt;
//  - the Leave box (it opens with Circle on the room page): kind 1 (the open link's own wait) passes every Cross for kCircleMs after a Circle,
//    as before; kind 2 (pre-plan, planning, cooldown) passes the next whole Cross press within kCircleMs, then holds again (the box's Yes; a
//    No spends it too). A Circle on the Battle settings page (its Back) opens no Leave box and arms nothing;
//  - any other Cross on the room page is held: a start attempt (held_new marks each new press, for the give-up's debounce).
// A kind 2 that drops to 0 is still held for kBridgeMs: the hand-offs between the blocks leave one 100 ms tick with none (a rendezvous retry: the
// failed link closes after native_poll set the pre-plan block for its tick), and a start in it would be a 2 vs 2 the host never chose.
// Never holds forever: the blocks end (the answer, the give-up, the cooldown), and start_check still refuses a mismatched fight.
inline constexpr uint64_t kPageMs = 500, kHudMs = 1500, kBoxMs = 120, kCircleMs = 10000, kBridgeMs = 300;
inline constexpr uint16_t kPadCross = 0x4000u, kPadCircle = 0x2000u;
// x ran in the last w ms before t; a clock stored on another thread after t was read counts as fresh (FIX review L2: no underflow)
inline bool fresh(uint64_t x, uint64_t t, uint64_t w) { return x && (x > t || t - x < w); }
class StartGate {
public:
    struct Out { uint16_t b = 0; bool held = false, held_new = false, passed_edge = false, box = false; };
    // b: port 0's buttons after the filters behind; page_ms / hud_ms / settings_ms: when the room scene, the fight HUD, the Battle settings page last ran
    Out step(uint16_t b, uint64_t t, bool running, int kind, uint64_t page_ms, uint64_t hud_ms, uint64_t settings_ms)
    {
        Out o; o.b = b;
        const uint16_t edges = (uint16_t)(b & ~prev_), raw = (uint16_t)(b & ~raw_prev_);
        prev_ = b; raw_prev_ = b;
        if (running) { passing_ = false; return o; }
        if (kind == 2) hard_ms_ = t;
        else if (kind == 0 && fresh(hard_ms_, t, kBridgeMs)) kind = 2;
        const bool settings = fresh(settings_ms, t, kBoxMs);
        if ((raw & kPadCircle) && !settings) { circle_ms_ = t; armed_ = true; }
        if (!(b & kPadCross)) { if (passing_ && pass_kind_ == 2) armed_ = false; passing_ = false; return o; }
        if (!fresh(page_ms, t, kPageMs) || fresh(hud_ms, t, kHudMs) || kind == 0) { o.passed_edge = (edges & kPadCross) != 0; return o; }
        const bool circle = armed_ && fresh(circle_ms_, t, kCircleMs);
        if (passing_ || settings || circle) {   // a box's Cross: it passes whole (a press that started passing is never cut)
            if (!passing_ && !settings) { passing_ = true; pass_kind_ = kind; }
            o.box = true; o.passed_edge = (edges & kPadCross) != 0;
            return o;
        }
        o.b = (uint16_t)(b & ~kPadCross);
        prev_ = (uint16_t)(prev_ & ~kPadCross);   // a press held through the wait counts as new once it passes (the latch)
        o.held = true; o.held_new = (raw & kPadCross) != 0;
        return o;
    }
private:
    uint16_t prev_ = 0, raw_prev_ = 0;
    uint64_t circle_ms_ = 0, hard_ms_ = 0;
    bool armed_ = false, passing_ = false;
    int pass_kind_ = 0;
};

// ---- FIX (test14 review M1): the host's wait and its give-up (main thread, every 100 ms tick; jsp_net_game.cpp one_poll runs it) ----
// wait: a block the give-up may end (the link's own wait, its planning, the pre-plan block; not the cooldown). held_ms: the last held Cross;
// presses: the count of held new presses (monotonic). The give-up comes kGiveUpMs after the first held press of this wait, and only once a
// second press was held too (a real start attempt: one stray Cross in a box the gate cannot see never ends 1 vs 1 for the room). A wait that
// drops for less than kWaitGapMs (the pre-plan to planning hand-off, a rendezvous retry: one tick) keeps its clock.
inline constexpr uint64_t kWaitGapMs = 1000;
struct WaitWatch {
    uint64_t since = 0, off_since = 0, first = 0;
    uint32_t base = 0;
    bool on = false;
    void reset() { since = off_since = first = 0; base = 0; on = false; }
    // true = give up now (and the watch is reset; only while wait). *recent: a press of this wait (or its gap) was held in the last 10 s (the notice).
    bool step(bool wait, uint64_t held_ms, uint32_t presses, uint64_t now, bool* recent = nullptr)
    {
        if (recent) *recent = false;
        if (!wait) {
            if (on && !off_since) off_since = now;
            if (on && now - off_since >= kWaitGapMs) reset();
        } else {
            off_since = 0;
            if (!on) { on = true; since = now; base = presses; first = 0; }
        }
        if (!on) return false;
        const uint32_t n = presses - base;
        if (n >= 1 && !first) first = held_ms >= since && held_ms <= now ? held_ms : now;
        if (recent) *recent = n >= 1 && held_ms && held_ms <= now && now - held_ms < 10000;
        if (wait && n >= 2 && now - first >= kGiveUpMs) { reset(); return true; }
        return false;
    }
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
