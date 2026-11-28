/* Host test of toolkit patch 7943 (installer/port/patches/7943-matching2-room-tag-and-port-room-list.patch): the port's room tag in the
 * room's external data and the port's own room list, driven through the REAL sceNpMatching2.c of an exported toolkit with psnr and sysutil
 * stubbed (the same stubs as the toolkit's own tests/test_np_matching2.c). No game, no server, no sockets.
 *   - no provider: the room data is byte for byte the title's (old behaviour);
 *   - with a tag: the title's 11 SDK external attributes (the most a title can set) come back first and unchanged through attrs_unpack, which
 *     every build (test13 and older) shares unchanged; the tag is the 12th and last; a title attribute with the tag's id, or a full set of 16,
 *     gets no tag; SetRoomDataExternal keeps one tag, last, and replaces a former owner's;
 *   - the title's SearchRoom never hands the tag to guest memory, even when it asks for every SDK id; its int filters still work;
 *   - the port's list request: its own reply, 2 s apart, one in flight, a dropped connection clears it, and it never changes the title's
 *     search answer or the join target (7924), in either reply order;
 *   - on_search's entry bound: a last room with an empty external blob is listed (it was dropped by the 34-byte bound).
 *   bash installer/tools/np_room_tag_test.sh TOOLKIT_DIR */
#define PS3_M2_LIST_LOST_MS 300   /* shortened for the give-up case (10 s in the build) */
#include "libs/network/sceNpMatching2.c"

#include <assert.h>
#ifdef _WIN32
#  define sleep_ms(ms) Sleep(ms)
#else
#  include <unistd.h>
#  define sleep_ms(ms) usleep((ms) * 1000)
#endif

uint8_t* vm_base;
int g_resv_store_active = 0;
uint32_t g_ww_lo = 0, g_ww_hi = 0;
void ppu_resv_break_store(uint64_t ea) { (void)ea; }
int  spu_coh_is_reserved(uint32_t addr) { (void)addr; return 0; }
void spu_lockline_lock(void) {}
void spu_lockline_unlock(void) {}
void spu_coh_notify_write(uint32_t addr) { (void)addr; }
void ps3_ww_report_inline(uint32_t addr, uint64_t val, int width) { (void)addr; (void)val; (void)width; }
s32 sceNpInit(u32 poolSize, void* poolPtr) { (void)poolSize; (void)poolPtr; return 0; }
s32 sceNpTerm(void) { return 0; }
void np_signaling_room_peer(const char* online_id, const u8 ip[4], u16 port, int up) { (void)online_id; (void)ip; (void)port; (void)up; }

/* psnr: connected; every request is queued (type, body, reply fn), answered by the test in any order */
typedef struct { uint8_t type; u8 body[4096]; u32 len; np_psnr_reply_fn fn; void* user; int open; } sent_t;
static sent_t s_sent[32];
static int s_nsent;
static int s_connected = 1;
static void (*s_push)(const psnr_msg*);   /* kept for np_psnr_on_push */
int np_psnr_enabled(void) { return 1; }
int np_psnr_connect(const char* comm_id) { (void)comm_id; return 0; }
int np_psnr_connected(void) { return s_connected; }
static uint32_t s_forgot;
void np_psnr_forget(uint32_t req) { s_forgot = req; }
uint32_t np_psnr_request(uint8_t type, const void* body, uint32_t len, np_psnr_reply_fn fn, void* user)
{
    assert(s_nsent < 32 && len <= 4096);
    sent_t* q = &s_sent[s_nsent++];
    q->type = type; q->len = len; memcpy(q->body, body, len); q->fn = fn; q->user = user; q->open = 1;
    return (uint32_t)s_nsent;
}
void np_psnr_on_push(void (*fn)(const psnr_msg*)) { s_push = fn; (void)s_push; }
void np_psnr_on_tick(void (*fn)(void)) { (void)fn; }
void np_psnr_punch(uint32_t user, const uint8_t ip[4], uint16_t port) { (void)user; (void)ip; (void)port; }
void np_psnr_peer_lock(void) {}
void np_psnr_peer_unlock(void) {}
void np_psnr_punch_locked(uint32_t user, const uint8_t ip[4], uint16_t port) { (void)user; (void)ip; (void)port; }
void np_psnr_peer_stats(uint32_t user) { (void)user; }
void np_psnr_peer_stats_locked(uint32_t user) { (void)user; }
void np_psnr_peer_gone(uint32_t user) { (void)user; }
void np_psnr_peer_gone_locked(uint32_t user) { (void)user; }
uint32_t np_psnr_request_after_probe(uint8_t type, const void* body, uint32_t len, np_psnr_reply_fn fn, void* user)
{
    return np_psnr_request(type, body, len, fn, user);
}
static u32 s_cb_opd;
static u64 s_cb[8];
static int s_ncb;
s32 cellSysutilQueueGuestCallbackArgs(u32 opd, const u64 args[8]) { s_cb_opd = opd; (void)s_cb_opd; memcpy(s_cb, args, sizeof(s_cb)); s_ncb++; return 0; }

static void srv_answer(int i, uint8_t type, const u8* data, u32 len)
{
    assert(s_sent[i].open);
    s_sent[i].open = 0;
    psnr_msg m = { type, (uint32_t)(i + 1), (u8*)data, len };
    s_sent[i].fn(s_sent[i].user, &m);
}

enum { CTXID = 0x100, COMM = 0x110, OPT = 0x120, REQID = 0x130, REQ = 0x200, ATTRS = 0x400, BIN = 0x600, IDS = 0x800, IFL = 0x900, BUF = 0x10000 };

static const char* s_tag = "jsr=1;ver=1234abcd;mode=2v2;rb=1;name=Friday";
static int s_tag_calls;
static int provider(char* out, int cap) { s_tag_calls++; const int n = (int)strlen(s_tag); if (n >= cap) return 0; memcpy(out, s_tag, (size_t)n + 1); return n; }
static int provider_none(char* out, int cap) { (void)out; (void)cap; return 0; }
static int provider_bad(char* out, int cap) { (void)cap; memcpy(out, "rb=1;ver=00000001", 18); return 17; }   /* not "jsr=": refused */

/* The title's CreateJoinRoom with `nint` searchable ints (0x4C..), the searchable bin 0x54 and bin externals 0x55, 0x56 (when nbin). */
static void title_create(u16 ctx, int nint, int nbin, u16 first_int)
{
    memset(vm_base + REQ, 0, 112);
    vm_write32(REQ + 16, 4);
    vm_write32(REQ + 20, 0);
    for (int i = 0; i < nint; i++) { vm_write16(ATTRS + i * 8, (u16)(first_int + i)); vm_write32(ATTRS + i * 8 + 4, 100u + (u32)i); }
    vm_write32(REQ + 32, ATTRS); vm_write32(REQ + 36, (u32)nint);
    memcpy(vm_base + BIN, "SBINxBIN1yBIN2z", 15);
    vm_write16(ATTRS + 0x100, 0x54); vm_write32(ATTRS + 0x104, BIN); vm_write32(ATTRS + 0x108, 5);
    vm_write32(REQ + 40, ATTRS + 0x100); vm_write32(REQ + 44, nbin ? 1 : 0);
    vm_write16(ATTRS + 0x110, 0x55); vm_write32(ATTRS + 0x114, BIN + 5); vm_write32(ATTRS + 0x118, 5);
    vm_write16(ATTRS + 0x11C, 0x56); vm_write32(ATTRS + 0x120, BIN + 10); vm_write32(ATTRS + 0x124, 5);
    vm_write32(REQ + 48, ATTRS + 0x110); vm_write32(REQ + 52, nbin ? 2 : 0);
    assert(sceNpMatching2CreateJoinRoom(ctx, REQ, OPT, REQID) == 0);
}
/* the external blob of the last CREATE_ROOM */
static void last_ext(const u8** p, u16* len)
{
    const sent_t* q = &s_sent[s_nsent - 1];
    assert(q->type == PSNR_CREATE_ROOM);
    *len = psnr_get16(q->body + 5); *p = q->body + 7;
}

int main(void)
{
    vm_base = (uint8_t*)calloc(1, 1u << 20);
    assert(sceNpMatching2Init2(0, 0, 0) == 0);
    memcpy(vm_base + COMM, "NPWR08138", 9);
    assert(sceNpMatching2CreateContext(0, COMM, 0, CTXID, 0) == 0);
    u16 ctx = vm_read16(CTXID);
    vm_write32(OPT, 0xCB00); vm_write32(OPT + 4, 0xA0);
    assert(sceNpMatching2ContextStartAsync(ctx, 0) == 0);

    /* ---- no provider: byte for byte the title's pack ---- */
    title_create(ctx, 8, 1, 0x4C);
    const u8* e; u16 el;
    last_ext(&e, &el);
    m2_attrs want = {0};
    attrs_read_int(&want, ATTRS, 8);
    attrs_read_bin(&want, ATTRS + 0x100, 1);
    attrs_read_bin(&want, ATTRS + 0x110, 2);
    u8 packed[4096];
    u32 pl = attrs_pack(&want, packed);
    assert(el == pl && !memcmp(e, packed, pl));
    u8 notag[4096]; memcpy(notag, e, el); const u16 notag_len = el;

    /* ---- with the tag: the 11 SDK attributes first and unchanged, the tag 12th and last ---- */
    ps3_np_matching2_set_advert_fn(provider);
    title_create(ctx, 8, 1, 0x4C);
    last_ext(&e, &el);
    assert(el == notag_len + 3 + 2 + strlen(s_tag) && !memcmp(e, notag, notag_len));   /* the title's bytes are a prefix: an appended attribute */
    m2_attrs got;
    attrs_unpack(&got, e, el);   /* the reader every build has (unchanged by 7943) */
    assert(got.n == 12);
    for (int i = 0; i < 11; i++) assert(got.a[i].id == want.a[i].id && got.a[i].kind == want.a[i].kind && (want.a[i].kind == 0 ? got.a[i].num == want.a[i].num : (got.a[i].len == want.a[i].len && !memcmp(got.a[i].bin, want.a[i].bin, want.a[i].len))));
    assert(got.a[11].id == PS3_M2_ADVERT_ATTR && got.a[11].kind == 1 && got.a[11].len == strlen(s_tag) && !memcmp(got.a[11].bin, s_tag, strlen(s_tag)));
    assert(PS3_M2_ADVERT_MAX < BIN_MAX && 11 + 1 <= ATTR_MAX);
    for (int i = 0; i < 11; i++) assert(want.a[i].id >= 0x4C && want.a[i].id <= 0x56 && want.a[i].id != PS3_M2_ADVERT_ATTR);
    u8 tagged[4096]; memcpy(tagged, e, el); const u16 tagged_len = el;

    /* a title attribute with the tag's id (outside the SDK range, so none should): left alone, no tag */
    title_create(ctx, 1, 0, PS3_M2_ADVERT_ATTR);
    last_ext(&e, &el);
    attrs_unpack(&got, e, el);
    assert(got.n == 1 && got.a[0].id == PS3_M2_ADVERT_ATTR && got.a[0].kind == 0 && got.a[0].num == 100);
    /* a full set (16 ints, more than the SDK allows): no tag, nothing displaced */
    title_create(ctx, 16, 0, 0x4C);
    last_ext(&e, &el);
    attrs_unpack(&got, e, el);
    assert(got.n == 16 && got.a[15].id == 0x4C + 15);
    /* a provider that gives nothing, or text that is not a tag: no tag */
    ps3_np_matching2_set_advert_fn(provider_none);
    title_create(ctx, 8, 1, 0x4C); last_ext(&e, &el);
    assert(el == notag_len && !memcmp(e, notag, el));
    ps3_np_matching2_set_advert_fn(provider_bad);
    title_create(ctx, 8, 1, 0x4C); last_ext(&e, &el);
    assert(el == notag_len && !memcmp(e, notag, el));
    ps3_np_matching2_set_advert_fn(provider);

    /* ---- the server answers the tagged CREATE_ROOM: room 9, we own it; ext as sent ---- */
    {
        const int ci = s_nsent - 1;
        u8 r[4096], *w = r;
        w = psnr_put64(w, 9); w = psnr_put16(w, 1); w = psnr_put16(w, 1); *w++ = 4; w = psnr_put32(w, 0);
        w = psnr_put16(w, tagged_len); memcpy(w, tagged, tagged_len); w += tagged_len;
        w = psnr_put16(w, 0); *w++ = 1;
        w = psnr_put16(w, 1); w = psnr_put32(w, 42); memset(w, 0, 16); memcpy(w, "homer", 5); w += 16;
        *w++ = 127; *w++ = 0; *w++ = 0; *w++ = 1; w = psnr_put16(w, 3658); *w++ = 1; w = psnr_put16(w, 0);
        for (int i = 0; i < s_nsent; i++) if (i != ci) s_sent[i].open = 0;   /* the earlier CREATE_ROOMs are not answered */
        srv_answer(ci, PSNR_ROOM_JOINED, r, (u32)(w - r));
        assert(s_ctx[ctx].room.in && s_ctx[ctx].room.ext.n == 12);
    }
    /* SetRoomDataExternal as owner: the title changes 0x4C; one tag, last */
    {
        memset(vm_base + REQ, 0, 32);
        vm_write64(REQ, 9);
        vm_write16(ATTRS, 0x4C); vm_write32(ATTRS + 4, 777);
        vm_write32(REQ + 8, ATTRS); vm_write32(REQ + 12, 1);
        assert(sceNpMatching2SetRoomDataExternal(ctx, REQ, OPT, REQID) == 0);
        const sent_t* q = &s_sent[s_nsent - 1];
        assert(q->type == PSNR_SET_ROOM_DATA && q->body[8] == 0);
        attrs_unpack(&got, q->body + 11, psnr_get16(q->body + 9));
        assert(got.n == 12 && got.a[0].id == 0x4C && got.a[0].num == 777 && got.a[11].id == PS3_M2_ADVERT_ATTR);
        int tags = 0; for (int i = 0; i < got.n; i++) tags += got.a[i].id == PS3_M2_ADVERT_ATTR;
        assert(tags == 1);
        /* a former owner's tag (host left, we own the room now) is replaced by ours */
        m2_attr* t = &s_ctx[ctx].room.ext.a[11];
        memcpy(t->bin, "jsr=1;ver=00000000;mode=1v1;rb=0;name=Old", 41); t->len = 41;
        assert(sceNpMatching2SetRoomDataExternal(ctx, REQ, OPT, REQID) == 0);
        q = &s_sent[s_nsent - 1];
        attrs_unpack(&got, q->body + 11, psnr_get16(q->body + 9));
        assert(got.n == 12 && got.a[11].len == strlen(s_tag) && !memcmp(got.a[11].bin, s_tag, strlen(s_tag)));
        /* JSP_ROOM_ADVERT=0 at that point (the provider gives nothing): the old tag goes, none is added */
        ps3_np_matching2_set_advert_fn(provider_none);
        assert(sceNpMatching2SetRoomDataExternal(ctx, REQ, OPT, REQID) == 0);
        q = &s_sent[s_nsent - 1];
        attrs_unpack(&got, q->body + 11, psnr_get16(q->body + 9));
        assert(got.n == 11);
        ps3_np_matching2_set_advert_fn(provider);
    }

    /* ---- the title's SearchRoom vs the port's list, both in flight, with a join target ---- */
    /* the ROOM_LIST both get: room 9 (tagged), room 10 (an old build's room, no tag), room 11 (empty external: the bound fix) */
    u8 list[4096], *w = list;
    w = psnr_put16(w, 3); w = psnr_put16(w, 3);
    w = psnr_put64(w, 9); memset(w, 0, 16); memcpy(w, "homer", 5); w += 16; *w++ = 1; *w++ = 4; w = psnr_put32(w, 0);
    w = psnr_put16(w, tagged_len); memcpy(w, tagged, tagged_len); w += tagged_len;
    w = psnr_put64(w, 10); memset(w, 0, 16); memcpy(w, "bart", 4); w += 16; *w++ = 2; *w++ = 4; w = psnr_put32(w, 0);
    w = psnr_put16(w, notag_len); memcpy(w, notag, notag_len); w += notag_len;
    w = psnr_put64(w, 11); memset(w, 0, 16); memcpy(w, "lisa", 4); w += 16; *w++ = 1; *w++ = 4; w = psnr_put32(w, 0);
    w = psnr_put16(w, 0);
    const u32 list_len = (u32)(w - list);
    for (int order = 0; order < 2; order++) {
        ps3_np_matching2_set_join_target(order == 0 ? 0 : 10);
        /* the title: range 1..20, int filter 0x4C EQ 100 (room 11 has none: filtered), asks for every SDK external id */
        memset(vm_base + REQ, 0, 56);
        vm_write32(REQ + 16, 1); vm_write32(REQ + 20, 20);
        vm_write8(IFL, 1); vm_write16(IFL + 4, 0x4C); vm_write32(IFL + 8, 100);
        vm_write32(REQ + 32, IFL); vm_write32(REQ + 36, 1);
        for (int i = 0; i < 11; i++) vm_write16(IDS + i * 2, (u16)(0x4C + i));
        vm_write32(REQ + 48, IDS); vm_write32(REQ + 52, 11);
        const int n0 = s_ncb;
        assert(sceNpMatching2SearchRoom(ctx, REQ, OPT, REQID) == 0);
        const int gi = s_nsent - 1;
        assert(s_sent[gi].type == PSNR_SEARCH_ROOMS);
        if (order == 1) sleep_ms(2100);   /* the port's refresh is 2 s apart */
        const int seq = ps3_np_matching2_list_rooms(0, 0);
        assert(seq == order + 1);
        const int pi = s_nsent - 1;
        assert(s_sent[pi].type == PSNR_SEARCH_ROOMS && psnr_get16(s_sent[pi].body) == 0 && psnr_get16(s_sent[pi].body + 2) == 100);
        assert(ps3_np_matching2_list_rooms(0, 0) == 0);   /* one in flight */
        const int ncb_before = s_ncb;
        u64 tr = 0;
        const int js0 = ps3_np_matching2_join_target(&tr);
        if (order == 0) { srv_answer(pi, PSNR_ROOM_LIST, list, list_len); assert(s_ncb == ncb_before && ps3_np_matching2_join_target(&tr) == js0); srv_answer(gi, PSNR_ROOM_LIST, list, list_len); }
        else { srv_answer(gi, PSNR_ROOM_LIST, list, list_len); const int js1 = ps3_np_matching2_join_target(&tr); srv_answer(pi, PSNR_ROOM_LIST, list, list_len); assert(ps3_np_matching2_join_target(&tr) == js1 && js1 == PS3_M2_JOIN_LISTED); }
        assert(s_ncb == n0 + 1 && s_cb[2] == 0x0106 && s_cb[4] == 0);   /* exactly one guest callback: the title's search */
        const u32 key = (u32)s_cb[3];
        assert(sceNpMatching2GetEventData(ctx, key, BUF, 0x8000) > 0);
        const u32 listed = vm_read32(BUF + 8);
        /* order 0: rooms 9 and 10 pass the 0x4C filter (11 has no attrs); order 1: the join target lists room 10 only */
        assert(listed == (order == 0 ? 2u : 1u));
        for (u32 rd = vm_read32(BUF + 12), k = 0; rd; rd = vm_read32(rd), k++) {
            const u64 id = vm_read64(rd + 24);
            assert(order == 0 ? id == 9 + k : id == 10);
            assert(vm_read32(rd + 68) == 8 && vm_read32(rd + 76) == 1 && vm_read32(rd + 84) == 2);   /* the SDK attributes, all of them */
            const u32 ba = vm_read32(rd + 80);
            for (u32 b = 0; b < vm_read32(rd + 84); b++) assert(vm_read16(ba + b * 12) != PS3_M2_ADVERT_ATTR);
            const u32 ia = vm_read32(rd + 64);
            for (u32 b = 0; b < 8; b++) assert(vm_read16(ia + b * 8) != PS3_M2_ADVERT_ATTR);
            const u32 sa = vm_read32(rd + 72);
            assert(vm_read16(sa) == 0x54);
        }
        /* the port's copy: the raw payload, a generation, and its round trip */
        u8 buf[8192]; int len = 0, st = -1, rtt = -2;
        const int gen = ps3_np_matching2_room_list(buf, (int)sizeof buf, &len, &st, &rtt);
        assert(gen == seq && len == (int)list_len && !memcmp(buf, list, list_len) && st == 0 && rtt >= 0 && rtt < 1000);
        assert(ps3_np_matching2_room_list(buf, 10, &len, NULL, NULL) == gen && len == -2);
    }
    ps3_np_matching2_set_join_target(0);

    /* the bound fix: the title lists a last room whose external blob is empty (no filter, nothing asked) */
    {
        memset(vm_base + REQ, 0, 56);
        vm_write32(REQ + 16, 1); vm_write32(REQ + 20, 20);
        assert(sceNpMatching2SearchRoom(ctx, REQ, OPT, REQID) == 0);
        srv_answer(s_nsent - 1, PSNR_ROOM_LIST, list, list_len);
        assert(sceNpMatching2GetEventData(ctx, (u32)s_cb[3], BUF, 0x8000) > 0);
        assert(vm_read32(BUF + 4) == 3 && vm_read32(BUF + 8) == 3);   /* rooms 9, 10 and 11 (11 was dropped with the 34-byte bound) */
    }
    /* pages: a later page may follow at once, a new refresh may not; a dropped connection clears the request */
    {
        assert(ps3_np_matching2_list_rooms(100, 100) == 3);
        srv_answer(s_nsent - 1, 0, NULL, 0);   /* the connection dropped before the reply */
        int len = 5, st = 0, rtt = 0;
        const int gen = ps3_np_matching2_room_list(NULL, 0, &len, &st, &rtt);
        assert(gen == 3 && len == -1 && st == 100 && rtt == -1);
        assert(ps3_np_matching2_list_rooms(0, 0) == 0);   /* the last refresh was under 2 s ago */
        s_connected = 0;
        sleep_ms(2100);
        assert(ps3_np_matching2_list_rooms(0, 0) == 0);   /* not connected: nothing sent */
        s_connected = 1;
        const int before = s_nsent;
        assert(ps3_np_matching2_list_rooms(0, 500) == 4 && s_nsent == before + 1 && psnr_get16(s_sent[before].body + 2) == 100);
        /* the give-up: request 4 is not answered; after PS3_M2_LIST_LOST_MS the next one (a later page: no 2 s rule) frees its slot */
        const int r4 = s_nsent - 1;
        assert(ps3_np_matching2_list_rooms(100, 0) == 0);   /* still in flight */
        sleep_ms(350);
        assert(ps3_np_matching2_list_rooms(100, 0) == 5 && s_forgot == (uint32_t)(r4 + 1));
        const int r5 = s_nsent - 1;
        len = 0;
        srv_answer(r4, PSNR_ROOM_LIST, list, list_len);   /* the late reply of 4 (in the build np_psnr would drop it: its slot is gone) */
        assert(ps3_np_matching2_room_list(NULL, 0, &len, NULL, NULL) == 3 && len == -1);   /* not taken for 5: still the answer of 3 */
        srv_answer(r5, PSNR_ROOM_LIST, list, list_len);
        u8 buf[8192];
        assert(ps3_np_matching2_room_list(buf, (int)sizeof buf, &len, NULL, NULL) == 5 && len == (int)list_len);
        /* a reply that lands between two requests is never taken for the next one: the number says whose it is */
        sleep_ms(2100);
        const int s6 = ps3_np_matching2_list_rooms(0, 0);
        assert(s6 == 6 && ps3_np_matching2_room_list(NULL, 0, NULL, NULL, NULL) == 5);
    }
    assert(s_tag_calls > 0);
    printf("np_room_tag_test: all passed\n");
    return 0;
}
