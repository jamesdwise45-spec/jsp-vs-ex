/* jsp_hdpak.h - the disc-locked HD texture pack reader (HD textures P3). Header only, C and C++, Windows only.
 * Used by the port (jsp_hdtex.cpp: the in-game loader's pack provider for toolkit patch 7996), by jsp-launcher.exe
 * (installer/launcher/launcher.c: `jsp-launcher.exe --hdtex-status`) and by the host test installer/tools/hdpak_test.cpp.
 * The builder is tools/hdtex/build_pack.py; the design is the HD textures plan, section 4.
 *
 * Files: <install>\hdtex\<name>.pak.000 .. .pak.NNN (volumes, each at most 2 GB) and <name>.sha256 (download check only).
 *
 * Crypto: SHA-256, HMAC-SHA256 and AES-256-GCM from Windows CNG (bcrypt.dll, loaded at run time; Wine/Proton implement the same
 * calls), HKDF-SHA256 (RFC 5869) built on that HMAC. No crypto primitive is implemented here. Without bcrypt.dll or GCM the pack
 * is "not readable" and the game draws the original textures.
 *
 * Container (little-endian). Volume 000 starts with a 512-byte plaintext header (also the AAD of the CEK wrap and of the index):
 *   0 magic "JSPHDTX\0" | 8 container_version u16 (1) | 10 reader_level u16 (1) | 12 pack_version u16 x3 | 18 n_regions u16
 *   20 n_volumes u16 (1..32) | 22 flags u16 (bit 0: 2x entries, bit 1: 4x entries) | 24 build_id[16] | 40 created u64 (unix s)
 *   48 region_off u64 | 56 region_len u32 | 60 index_count u32 | 64 index_off u64 | 72 index_len u32 | 76 index_nonce[12]
 *   88 volume_size u64 x32 | 344..507 zero | 508 crc32 of bytes 0..507
 * Region table (plaintext, in volume 000), n_regions entries:
 *   title_id[10] (BLUS31519 ...) | app_ver[6] | kdf_salt[32] | wrap_nonce[12] | wrap_ct[32] | wrap_tag[16] | n_files u8, and per file
 *   path_len u16, path (UTF-8, '/'-separated, under the disc root), size u64, n_ranges u8, n_ranges x (offset u64, length u32)
 * Index (AES-256-GCM under the CEK, nonce index_nonce, AAD the header; in volume 000): index_count entries of 48 bytes, sorted by
 *   (hash, w, h, fmt):  0 hash u64 | 8 guest_w u16 | 10 guest_h u16 | 12 rsx_fmt u8 | 13 class u8 | 14 flags u16 | 16 volume u16
 *   18 comp u8 (0 = stored) | 19 mips u8 | 20 res_w u16 | 22 res_h u16 | 24 offset u64 | 32 stored_len u32 (ciphertext + 16-byte tag)
 *   36 raw_len u32 | 40 dxgi u32 | 44 reserved u32
 * Blob i: AES-256-GCM under the CEK, nonce = build_id[0..3] || i (u64 LE), AAD = its 48 index bytes, plaintext = the whole .dds file.
 *   The index nonce is build_id[0..3] || 0xFFFFFFFFFFFFFFFF, so no two chunks of a pack share a nonce, and the CEK is random per build.
 * Disc key: disc_digest = SHA-256("jsphd disc v1\0" || title_id[10] || per file: path_len u16 || path || size u64 || SHA-256(its
 *   ranges' bytes in order)); KEK = HKDF-SHA256(ikm disc_digest, salt kdf_salt, info "jsphd v1 " || title_id[10] || build_id, 32);
 *   CEK = GCM-open(KEK, wrap_nonce, wrap_ct, wrap_tag, AAD header || title_id[10]). A wrong disc fails the tag: "disc not matched".
 */
#ifndef JSP_HDPAK_H
#define JSP_HDPAK_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <bcrypt.h>

enum {
    JHP_ON = 0,              /* pack open, index decrypted */
    JHP_NOT_INSTALLED = 1,   /* no <name>.pak.000 in the pack folder */
    JHP_DISC_NOT_MATCHED = 2,/* the disc's files are missing, have other sizes, or the key does not open the pack */
    JHP_REGION_MISSING = 3,  /* the pack has no entry for this disc's title id */
    JHP_DAMAGED = 4,         /* bad header, missing or truncated volume, bad index */
    JHP_TOO_NEW = 5,         /* a container this reader does not know */
    JHP_NOT_READABLE = 6,    /* no bcrypt.dll / AES-GCM on this system */
    JHP_OFF = 7              /* HD_TEXTURES=0 (status only; jhp_open never returns it) */
};

#define JHP_HDR 512
#define JHP_ENT 48
#define JHP_MAXVOL 32
#define JHP_CONTAINER 1
#define JHP_READER_LEVEL 1

typedef struct {
    int state;
    char why[160];              /* the detail of a failure ("volume 001 truncated") */
    char title[16];             /* the disc's title id */
    uint16_t ver[3];
    uint16_t flags;
    uint32_t count;             /* index entries */
    uint8_t hdr[JHP_HDR];
    uint8_t cek[32];
    uint8_t* index;             /* count * JHP_ENT bytes, plaintext */
    int nvol;
    HANDLE vol[JHP_MAXVOL];
    uint64_t volsz[JHP_MAXVOL];
    char base[600];             /* <dir>\<name> (without .pak.NNN) */
} jhp_pack;

/* ---- CNG, loaded at run time --------------------------------------------------------------------------------------------- */

typedef NTSTATUS (WINAPI *jhp_open_alg_t)(BCRYPT_ALG_HANDLE*, LPCWSTR, LPCWSTR, ULONG);
typedef NTSTATUS (WINAPI *jhp_set_prop_t)(BCRYPT_HANDLE, LPCWSTR, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *jhp_gen_key_t)(BCRYPT_ALG_HANDLE, BCRYPT_KEY_HANDLE*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *jhp_decrypt_t)(BCRYPT_KEY_HANDLE, PUCHAR, ULONG, VOID*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG*, ULONG);
typedef NTSTATUS (WINAPI *jhp_destroy_key_t)(BCRYPT_KEY_HANDLE);
typedef NTSTATUS (WINAPI *jhp_create_hash_t)(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *jhp_hash_data_t)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *jhp_finish_hash_t)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
typedef NTSTATUS (WINAPI *jhp_destroy_hash_t)(BCRYPT_HASH_HANDLE);

typedef struct {
    int st;                              /* 0 not tried, 1 ready, -1 not available */
    jhp_open_alg_t open_alg; jhp_set_prop_t set_prop; jhp_gen_key_t gen_key; jhp_decrypt_t decrypt; jhp_destroy_key_t destroy_key;
    jhp_create_hash_t create_hash; jhp_hash_data_t hash_data; jhp_finish_hash_t finish_hash; jhp_destroy_hash_t destroy_hash;
    BCRYPT_ALG_HANDLE sha, hmac, aes;
} jhp_cng_t;
static jhp_cng_t s_jhp_cng;
static int s_jhp_no_crypto;              /* host test: act as if bcrypt.dll were missing */
static INIT_ONCE s_jhp_once = INIT_ONCE_STATIC_INIT;

static inline BOOL CALLBACK jhp_cng_init_cb(PINIT_ONCE o, PVOID a, PVOID* c)
{
    (void)o; (void)a; (void)c;
    jhp_cng_t* g = &s_jhp_cng;
    g->st = -1;
    HMODULE m = s_jhp_no_crypto ? NULL : LoadLibraryA("bcrypt.dll");
    if (!m) return TRUE;
    g->open_alg = (jhp_open_alg_t)(void*)GetProcAddress(m, "BCryptOpenAlgorithmProvider");
    g->set_prop = (jhp_set_prop_t)(void*)GetProcAddress(m, "BCryptSetProperty");
    g->gen_key = (jhp_gen_key_t)(void*)GetProcAddress(m, "BCryptGenerateSymmetricKey");
    g->decrypt = (jhp_decrypt_t)(void*)GetProcAddress(m, "BCryptDecrypt");
    g->destroy_key = (jhp_destroy_key_t)(void*)GetProcAddress(m, "BCryptDestroyKey");
    g->create_hash = (jhp_create_hash_t)(void*)GetProcAddress(m, "BCryptCreateHash");
    g->hash_data = (jhp_hash_data_t)(void*)GetProcAddress(m, "BCryptHashData");
    g->finish_hash = (jhp_finish_hash_t)(void*)GetProcAddress(m, "BCryptFinishHash");
    g->destroy_hash = (jhp_destroy_hash_t)(void*)GetProcAddress(m, "BCryptDestroyHash");
    if (!g->open_alg || !g->set_prop || !g->gen_key || !g->decrypt || !g->destroy_key || !g->create_hash || !g->hash_data ||
        !g->finish_hash || !g->destroy_hash) return TRUE;
    if (g->open_alg(&g->sha, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return TRUE;
    if (g->open_alg(&g->hmac, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return TRUE;
    if (g->open_alg(&g->aes, BCRYPT_AES_ALGORITHM, NULL, 0) < 0) return TRUE;
    if (g->set_prop(g->aes, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, (ULONG)sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0) return TRUE;
    g->st = 1;
    return TRUE;
}
/* 1 = SHA-256, HMAC and AES-GCM are available. */
static inline int jhp_cng(void)
{
    InitOnceExecuteOnce(&s_jhp_once, jhp_cng_init_cb, NULL, NULL);
    return s_jhp_cng.st == 1;
}

/* Streaming SHA-256 (or HMAC-SHA256 with a key). */
typedef struct { BCRYPT_HASH_HANDLE h; int ok; } jhp_hash;
static inline void jhp_hash_begin(jhp_hash* x, const uint8_t* key, size_t keyn)
{
    x->h = NULL; x->ok = 0;
    if (!jhp_cng()) return;
    if (s_jhp_cng.create_hash(key ? s_jhp_cng.hmac : s_jhp_cng.sha, &x->h, NULL, 0, (PUCHAR)key, (ULONG)keyn, 0) >= 0) x->ok = 1;
}
static inline void jhp_hash_add(jhp_hash* x, const void* d, size_t n)
{
    if (x->ok && n && s_jhp_cng.hash_data(x->h, (PUCHAR)d, (ULONG)n, 0) < 0) x->ok = 0;
}
static inline int jhp_hash_end(jhp_hash* x, uint8_t out[32])
{
    int ok = x->ok;
    if (x->h) { if (ok && s_jhp_cng.finish_hash(x->h, out, 32, 0) < 0) ok = 0; s_jhp_cng.destroy_hash(x->h); }
    x->h = NULL;
    return ok;
}
static inline int jhp_sha256(const void* d, size_t n, uint8_t out[32])
{
    jhp_hash x; jhp_hash_begin(&x, NULL, 0); jhp_hash_add(&x, d, n); return jhp_hash_end(&x, out);
}
static inline int jhp_hmac(const uint8_t* key, size_t keyn, const void* d, size_t n, uint8_t out[32])
{
    static const uint8_t z = 0;
    jhp_hash x; jhp_hash_begin(&x, keyn ? key : &z, keyn ? keyn : 0); jhp_hash_add(&x, d, n); return jhp_hash_end(&x, out);
}
/* HKDF-SHA256 (RFC 5869), out_n <= 255 * 32. */
static inline int jhp_hkdf(const uint8_t* salt, size_t saltn, const uint8_t* ikm, size_t ikmn, const uint8_t* info, size_t infon,
                    uint8_t* out, size_t out_n)
{
    uint8_t zero[32] = {0}, prk[32], t[32];
    if (out_n > 255 * 32) return 0;
    if (!jhp_hmac(saltn ? salt : zero, saltn ? saltn : 32, ikm, ikmn, prk)) { SecureZeroMemory(prk, sizeof prk); return 0; }   /* extract */
    size_t done = 0, tn = 0;
    for (uint8_t i = 1; done < out_n; i++) {                                              /* expand */
        jhp_hash x; jhp_hash_begin(&x, prk, 32); jhp_hash_add(&x, t, tn); jhp_hash_add(&x, info, infon); jhp_hash_add(&x, &i, 1);
        if (!jhp_hash_end(&x, t)) { SecureZeroMemory(prk, sizeof prk); SecureZeroMemory(t, sizeof t); return 0; }
        tn = 32;
        const size_t k = out_n - done < 32 ? out_n - done : 32;
        memcpy(out + done, t, k); done += k;
    }
    SecureZeroMemory(prk, sizeof prk); SecureZeroMemory(t, sizeof t);
    return 1;
}
/* AES-256-GCM open: 1 = the tag matched and pt holds ctn bytes; 0 = tag mismatch or no CNG. pt may equal ct. */
static inline int jhp_gcm_open(const uint8_t key[32], const uint8_t nonce[12], const uint8_t* aad, size_t aadn,
                        const uint8_t* ct, size_t ctn, const uint8_t tag[16], uint8_t* pt)
{
    if (!jhp_cng() || ctn > 0x7FFFFFFF) return 0;
    BCRYPT_KEY_HANDLE k = NULL;
    if (s_jhp_cng.gen_key(s_jhp_cng.aes, &k, NULL, 0, (PUCHAR)key, 32, 0) < 0) return 0;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO ai;
    BCRYPT_INIT_AUTH_MODE_INFO(ai);
    uint8_t n12[12], t16[16];
    memcpy(n12, nonce, 12); memcpy(t16, tag, 16);
    ai.pbNonce = n12; ai.cbNonce = 12; ai.pbAuthData = (PUCHAR)aad; ai.cbAuthData = (ULONG)aadn; ai.pbTag = t16; ai.cbTag = 16;
    ULONG got = 0;
    const NTSTATUS st = s_jhp_cng.decrypt(k, (PUCHAR)ct, (ULONG)ctn, &ai, NULL, 0, pt, (ULONG)ctn, &got, 0);
    s_jhp_cng.destroy_key(k);
    return st >= 0 && got == ctn;
}

/* ---- small helpers ------------------------------------------------------------------------------------------------------- */

static inline uint16_t jhp_u16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t jhp_u32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint64_t jhp_u64(const uint8_t* p) { return (uint64_t)jhp_u32(p) | ((uint64_t)jhp_u32(p + 4) << 32); }

static inline uint32_t jhp_crc32(const uint8_t* p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}

/* The nonce of blob i (and of the index, i = UINT64_MAX). */
static inline void jhp_nonce(const uint8_t build_id[16], uint64_t i, uint8_t out[12])
{
    memcpy(out, build_id, 4);
    for (int k = 0; k < 8; k++) out[4 + k] = (uint8_t)(i >> (8 * k));
}

static inline int jhp_read_at(HANDLE f, uint64_t off, void* buf, uint32_t n)
{
    OVERLAPPED o; memset(&o, 0, sizeof o);
    o.Offset = (DWORD)off; o.OffsetHigh = (DWORD)(off >> 32);
    DWORD got = 0;
    return ReadFile(f, buf, n, &got, &o) && got == n;
}
static inline HANDLE jhp_open_ro(const char* path)
{
    return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
}
static inline int jhp_size(HANDLE f, uint64_t* sz)
{
    LARGE_INTEGER li; if (!GetFileSizeEx(f, &li)) return 0; *sz = (uint64_t)li.QuadPart; return 1;
}

/* The TITLE_ID of <disc>/PS3_GAME/PARAM.SFO (the PSF format). 1 = found. */
static inline int jhp_sfo_title(const char* disc, char* out, size_t n)
{
    char p[700]; snprintf(p, sizeof p, "%s/PS3_GAME/PARAM.SFO", disc);
    FILE* f = fopen(p, "rb");
    if (!f) return 0;
    uint8_t b[8192]; const size_t len = fread(b, 1, sizeof b, f); fclose(f);
    if (len < 20 || memcmp(b, "\0PSF", 4)) return 0;
    const uint32_t kt = jhp_u32(b + 8), dt = jhp_u32(b + 12), ne = jhp_u32(b + 16);
    for (uint32_t i = 0; i < ne && 20 + 16 * (size_t)(i + 1) <= len; i++) {
        const uint8_t* e = b + 20 + 16 * i;
        const size_t ko = (size_t)kt + jhp_u16(e), dl = jhp_u32(e + 4), dof = (size_t)dt + jhp_u32(e + 12);
        if (ko + 9 > len || strncmp((const char*)b + ko, "TITLE_ID", 9)) continue;
        if (dof + dl > len || !dl) return 0;
        size_t k = 0;
        for (; k < dl && k + 1 < n && b[dof + k]; k++) out[k] = (char)b[dof + k];
        out[k] = 0;
        return k > 0;
    }
    return 0;
}

static inline int jhp_fail(jhp_pack* p, int st, const char* why)
{
    p->state = st;
    snprintf(p->why, sizeof p->why, "%s", why ? why : "");
    return st;
}

/* The pack in dir: the *.pak.000 with the highest pack_version among those whose header reads. base gets "<dir>\<name>". */
static inline int jhp_find(const char* dir, char* base, size_t n)
{
    char pat[700]; snprintf(pat, sizeof pat, "%s\\*.pak.000", dir);
    WIN32_FIND_DATAA fd; HANDLE fh = FindFirstFileA(pat, &fd);
    if (fh == INVALID_HANDLE_VALUE) return 0;
    uint64_t best = 0; int found = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        size_t l = strlen(fd.cFileName);
        if (l <= 8) continue;
        char path[700]; snprintf(path, sizeof path, "%s\\%s", dir, fd.cFileName);
        uint64_t v = 1;   /* a file with a bad header still counts, so the reason is named */
        HANDLE f = jhp_open_ro(path);
        if (f != INVALID_HANDLE_VALUE) {
            uint8_t h[24];
            if (jhp_read_at(f, 0, h, 24) && !memcmp(h, "JSPHDTX\0", 8))
                v = 2 + (((uint64_t)jhp_u16(h + 12) << 32) | ((uint64_t)jhp_u16(h + 14) << 16) | jhp_u16(h + 16));
            CloseHandle(f);
        }
        if (!found || v > best) { best = v; found = 1; snprintf(base, n, "%s\\%.*s", dir, (int)(l - 8), fd.cFileName); }
    } while (FindNextFileA(fh, &fd));
    FindClose(fh);
    return found;
}

#define JHP_RANGE_MAX (1u << 20)          /* one range */
#define JHP_READ_MAX  (64ull << 20)       /* all ranges of one region together: the disc check reads at most 64 MiB */
/* A region file path: relative, '/'-separated, no ".." segment, no '\', ':' or control characters (a file under the disc root). */
static inline int jhp_path_ok(const char* s, size_t n)
{
    if (!n || s[0] == '/') return 0;
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == '\\' || c == ':' || c == 0x7F) return 0;
        if (c == '.' && i + 1 < n && s[i + 1] == '.' && (i == 0 || s[i - 1] == '/') && (i + 2 == n || s[i + 2] == '/')) return 0;
    }
    return 1;
}

/* The disc digest of one region entry (r points at its n_files byte; end bounds the table). 1 = computed, 0 = a file is missing or
 * has another size (*why says which), -1 = the entry is malformed. *next = the byte after the entry. */
static inline int jhp_disc_digest(const char* disc, const char* title10, const uint8_t* r, const uint8_t* end, uint8_t out[32],
                           const uint8_t** next, char* why, size_t whyn)
{
    if (r >= end) return -1;
    const int nf = *r++;
    uint64_t total = 0;
    jhp_hash d; jhp_hash_begin(&d, NULL, 0);
    jhp_hash_add(&d, "jsphd disc v1", 14);
    jhp_hash_add(&d, title10, 10);
    uint8_t* buf = (uint8_t*)malloc(1u << 20);
    int ok = buf ? 1 : -1;
    for (int i = 0; i < nf && ok == 1; i++) {
        if (end - r < 2) { ok = -1; break; }
        const uint16_t pl = jhp_u16(r);
        if ((size_t)(end - r) < 2u + pl + 9u || pl == 0 || pl > 400) { ok = -1; break; }
        char rel[420]; memcpy(rel, r + 2, pl); rel[pl] = 0;
        if (!jhp_path_ok(rel, pl)) { ok = -1; break; }   /* the region table is not authenticated: only plain paths under the disc root */
        const uint8_t* pp = r + 2;
        const uint64_t want = jhp_u64(r + 2 + pl);
        const int nr = r[10 + pl];
        r += 11 + pl;
        if ((size_t)(end - r) < (size_t)nr * 12u) { ok = -1; break; }
        jhp_hash_add(&d, pp - 2, 2); jhp_hash_add(&d, pp, pl); jhp_hash_add(&d, pp + pl, 8);
        char path[1100]; snprintf(path, sizeof path, "%s/%s", disc, rel);
        HANDLE f = jhp_open_ro(path);
        uint64_t sz = 0;
        if (f == INVALID_HANDLE_VALUE) { snprintf(why, whyn, "%s missing", rel); ok = 0; break; }
        if (!jhp_size(f, &sz) || sz != want) { snprintf(why, whyn, "%s has another size", rel); CloseHandle(f); ok = 0; break; }
        jhp_hash fh; jhp_hash_begin(&fh, NULL, 0);
        for (int k = 0; k < nr && ok == 1; k++, r += 12) {
            uint64_t off = jhp_u64(r); uint32_t len = jhp_u32(r + 8);
            if (len > JHP_RANGE_MAX || off > sz || len > sz - off) { ok = -1; break; }
            if ((total += len) > JHP_READ_MAX) { ok = -1; break; }   /* bounds the start-up reads of a hostile pack */
            if (!jhp_read_at(f, off, buf, len)) { snprintf(why, whyn, "%s could not be read", rel); ok = 0; break; }
            jhp_hash_add(&fh, buf, len);
        }
        CloseHandle(f);
        uint8_t fd[32];
        if (!jhp_hash_end(&fh, fd)) { if (ok == 1) ok = -1; break; }
        if (ok == 1) jhp_hash_add(&d, fd, 32);
    }
    free(buf);
    if (!jhp_hash_end(&d, out) && ok == 1) ok = -1;
    *next = r;
    return ok;
}

static inline void jhp_close(jhp_pack* p)
{
    for (int i = 0; i < p->nvol; i++) if (p->vol[i] && p->vol[i] != INVALID_HANDLE_VALUE) CloseHandle(p->vol[i]);
    p->nvol = 0;
    free(p->index); p->index = NULL;
    SecureZeroMemory(p->cek, sizeof p->cek);
}

/* Open the pack in pack_dir for the disc at disc_root. title = the disc's title id, or NULL to read it from PARAM.SFO.
 * Returns the state (also p->state); JHP_ON = ready for jhp_load. On failure nothing stays open. */
static inline int jhp_open(jhp_pack* p, const char* pack_dir, const char* disc_root, const char* title)
{
    memset(p, 0, sizeof *p);
    if (!pack_dir || !*pack_dir || !jhp_find(pack_dir, p->base, sizeof p->base)) return jhp_fail(p, JHP_NOT_INSTALLED, "");
    if (!jhp_cng()) return jhp_fail(p, JHP_NOT_READABLE, "AES-GCM (bcrypt.dll) is not available");
    if (title && *title) snprintf(p->title, sizeof p->title, "%s", title);
    else if (!disc_root || !jhp_sfo_title(disc_root, p->title, sizeof p->title)) snprintf(p->title, sizeof p->title, "unknown");
    char path[700]; snprintf(path, sizeof path, "%s.pak.000", p->base);
    HANDLE v0 = jhp_open_ro(path);
    if (v0 == INVALID_HANDLE_VALUE) return jhp_fail(p, JHP_DAMAGED, "volume 000 cannot be opened");
    p->vol[0] = v0; p->nvol = 1;
    uint8_t* h = p->hdr;
    if (!jhp_read_at(v0, 0, h, JHP_HDR) || memcmp(h, "JSPHDTX\0", 8)) { jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "bad header"); }
    if (jhp_u16(h + 8) != JHP_CONTAINER || jhp_u16(h + 10) > JHP_READER_LEVEL) { jhp_close(p); return jhp_fail(p, JHP_TOO_NEW, "made for a newer port"); }
    if (jhp_crc32(h, 508) != jhp_u32(h + 508)) { jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "bad header"); }
    for (int k = 0; k < 3; k++) p->ver[k] = jhp_u16(h + 12 + 2 * k);
    const int nreg = jhp_u16(h + 18), nvol = jhp_u16(h + 20);
    p->flags = jhp_u16(h + 22);
    const uint8_t* bid = h + 24;
    const uint64_t roff = jhp_u64(h + 48), ioff = jhp_u64(h + 64);
    const uint32_t rlen = jhp_u32(h + 56), icount = jhp_u32(h + 60), ilen = jhp_u32(h + 72);
    if (nvol < 1 || nvol > JHP_MAXVOL || rlen > (1u << 20) || icount > (1u << 22) || ilen != icount * (uint64_t)JHP_ENT + 16) {
        jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "bad header");
    }
    /* volumes: all present, each exactly its size */
    for (int i = 0; i < nvol; i++) {
        p->volsz[i] = jhp_u64(h + 88 + 8 * i);
        if (i) {
            snprintf(path, sizeof path, "%s.pak.%03d", p->base, i);
            p->vol[i] = jhp_open_ro(path); p->nvol = i + 1;
            if (p->vol[i] == INVALID_HANDLE_VALUE) {
                p->vol[i] = NULL; char w[64]; snprintf(w, sizeof w, "volume %03d missing", i); jhp_close(p); return jhp_fail(p, JHP_DAMAGED, w);
            }
        }
        uint64_t sz = 0;
        if (!jhp_size(p->vol[i], &sz) || sz != p->volsz[i]) {
            char w[64]; snprintf(w, sizeof w, "volume %03d %s", i, sz < p->volsz[i] ? "truncated" : "has another size");
            jhp_close(p); return jhp_fail(p, JHP_DAMAGED, w);
        }
    }
    if (roff > p->volsz[0] || rlen > p->volsz[0] - roff || ioff > p->volsz[0] || ilen > p->volsz[0] - ioff) { jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "bad header"); }
    /* the region of this disc */
    uint8_t* rt = (uint8_t*)malloc(rlen ? rlen : 1);
    if (!rt || !jhp_read_at(v0, roff, rt, rlen)) { free(rt); jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "region table unreadable"); }
    char t10[10]; memset(t10, 0, sizeof t10); memcpy(t10, p->title, strlen(p->title) < 10 ? strlen(p->title) : 10);
    const uint8_t* r = rt; const uint8_t* end = rt + rlen;
    int found = 0, st = JHP_REGION_MISSING; char why[160] = "";
    for (int i = 0; i < nreg; i++) {
        if (end - r < 10 + 6 + 32 + 12 + 32 + 16 + 1) { st = JHP_DAMAGED; snprintf(why, sizeof why, "region table"); break; }
        const uint8_t* e = r;
        const int mine = !memcmp(e, t10, 10);
        const uint8_t* nx = NULL; uint8_t dd[32];
        if (!mine) {   /* skip the entry: parse its file list without touching any file */
            const uint8_t* q = e + 108; int nf = *q++, bad = 0;
            for (int k = 0; k < nf && !bad; k++) {
                if (end - q < 2) { bad = 1; break; }
                const uint16_t pl = jhp_u16(q);
                if ((size_t)(end - q) < 11u + pl) { bad = 1; break; }
                const int nr = q[10 + pl]; q += 11 + pl;
                if ((size_t)(end - q) < (size_t)nr * 12u) { bad = 1; break; }
                q += (size_t)nr * 12u;
            }
            if (bad) { st = JHP_DAMAGED; snprintf(why, sizeof why, "region table"); break; }
            r = q; continue;
        }
        found = 1;
        const int dr = jhp_disc_digest(disc_root ? disc_root : ".", t10, e + 108, end, dd, &nx, why, sizeof why);
        if (dr < 0) { st = JHP_DAMAGED; snprintf(why, sizeof why, "region table"); break; }
        if (dr == 0) { st = JHP_DISC_NOT_MATCHED; break; }
        uint8_t info[9 + 10 + 16]; memcpy(info, "jsphd v1 ", 9); memcpy(info + 9, t10, 10); memcpy(info + 19, bid, 16);
        uint8_t kek[32];
        if (!jhp_hkdf(e + 16, 32, dd, 32, info, sizeof info, kek, 32)) { st = JHP_NOT_READABLE; snprintf(why, sizeof why, "HKDF failed"); break; }
        uint8_t aad[JHP_HDR + 10]; memcpy(aad, h, JHP_HDR); memcpy(aad + JHP_HDR, t10, 10);
        const int ok = jhp_gcm_open(kek, e + 48, aad, sizeof aad, e + 60, 32, e + 92, p->cek);
        SecureZeroMemory(kek, sizeof kek); SecureZeroMemory(dd, sizeof dd);
        if (!ok) { st = JHP_DISC_NOT_MATCHED; snprintf(why, sizeof why, "the disc's key does not open the pack"); break; }
        st = JHP_ON;
        break;
    }
    free(rt);
    if (st != JHP_ON) {
        jhp_close(p);
        if (!found && st == JHP_REGION_MISSING) snprintf(why, sizeof why, "%s is not in this pack", p->title);
        return jhp_fail(p, st, why);
    }
    /* the index */
    uint8_t* ib = (uint8_t*)malloc(ilen);
    if (!ib || !jhp_read_at(v0, ioff, ib, ilen)) { free(ib); jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "index unreadable"); }
    uint8_t n12[12]; jhp_nonce(bid, UINT64_MAX, n12);
    if (memcmp(n12, h + 76, 12) || !jhp_gcm_open(p->cek, n12, h, JHP_HDR, ib, ilen - 16, ib + ilen - 16, ib)) {
        free(ib); jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "index does not decrypt");
    }
    p->index = ib; p->count = icount;
    for (uint32_t i = 0; i < icount; i++) {   /* bounds of every blob, once */
        const uint8_t* x = ib + (size_t)i * JHP_ENT;
        const unsigned vol = jhp_u16(x + 16); const uint64_t off = jhp_u64(x + 24); const uint32_t sl = jhp_u32(x + 32);
        if ((int)vol >= nvol || sl < 16 + 128 || sl > (256u << 20) || off > p->volsz[vol] || sl > p->volsz[vol] - off || jhp_u32(x + 36) != sl - 16 || x[18] != 0) {
            jhp_close(p); return jhp_fail(p, JHP_DAMAGED, "index entry out of range");
        }
    }
    p->state = JHP_ON; p->why[0] = 0;
    return JHP_ON;
}

/* Entry i's key fields. */
static inline void jhp_entry(const jhp_pack* p, uint32_t i, uint64_t* hash, uint32_t* w, uint32_t* h, uint32_t* fmt, int* cls)
{
    const uint8_t* x = p->index + (size_t)i * JHP_ENT;
    *hash = jhp_u64(x); *w = jhp_u16(x + 8); *h = jhp_u16(x + 10); *fmt = x[12]; if (cls) *cls = x[13];
}

/* Read and decrypt blob i: *out = the .dds file bytes (malloc, the caller frees), *n its size. Any thread. 1 = ok. */
static inline int jhp_load(const jhp_pack* p, uint32_t i, uint8_t** out, size_t* n, const char** why)
{
    *out = NULL; *n = 0;
    if (p->state != JHP_ON || i >= p->count) { *why = "no such entry"; return 0; }
    const uint8_t* x = p->index + (size_t)i * JHP_ENT;
    const unsigned vol = jhp_u16(x + 16); const uint64_t off = jhp_u64(x + 24); const uint32_t sl = jhp_u32(x + 32);
    uint8_t* b = (uint8_t*)malloc(sl);
    if (!b) { *why = "out of memory"; return 0; }
    if (!jhp_read_at(p->vol[vol], off, b, sl)) { free(b); *why = "read error"; return 0; }
    uint8_t n12[12]; jhp_nonce(p->hdr + 24, i, n12);
    if (!jhp_gcm_open(p->cek, n12, x, JHP_ENT, b, sl - 16, b + sl - 16, b)) { free(b); *why = "bad tag (damaged download)"; return 0; }
    *out = b; *n = sl - 16;
    return 1;
}

/* The state's word for the status file ("state=..."). */
static inline const char* jhp_state_name(int st)
{
    switch (st) {
    case JHP_ON: return "on"; case JHP_NOT_INSTALLED: return "not_installed"; case JHP_DISC_NOT_MATCHED: return "disc_not_matched";
    case JHP_REGION_MISSING: return "region_missing"; case JHP_DAMAGED: return "damaged"; case JHP_TOO_NEW: return "too_new";
    case JHP_NOT_READABLE: return "not_readable"; case JHP_OFF: return "off";
    }
    return "unknown";
}
/* The one status line, as the game logs it and `jsp-launcher.exe --hdtex-status` prints it. */
static inline void jhp_status_line(const jhp_pack* p, int st, char* out, size_t n)
{
    switch (st) {
    case JHP_ON:
        snprintf(out, n, "HD textures: on (pack %u.%u.%u%s, %u textures, disc %s)", p->ver[0], p->ver[1], p->ver[2],
                 (p->flags & 3) == 3 ? ", 2x+4x" : (p->flags & 2) ? ", 4x" : ", 2x", (unsigned)p->count, p->title); break;
    case JHP_OFF: snprintf(out, n, "HD textures: off (the HD textures box is unticked)"); break;
    case JHP_NOT_INSTALLED: snprintf(out, n, "HD textures: not installed"); break;
    case JHP_DISC_NOT_MATCHED: snprintf(out, n, "HD textures: disc not matched (%s): original textures%s%s%s", p->title,
                                        p->why[0] ? " (" : "", p->why, p->why[0] ? ")" : ""); break;
    case JHP_REGION_MISSING: snprintf(out, n, "HD textures: region missing (%s is not in this pack): original textures", p->title); break;
    case JHP_DAMAGED: snprintf(out, n, "HD textures: pack damaged (%s): original textures", p->why); break;
    case JHP_TOO_NEW: snprintf(out, n, "HD textures: pack too new for this port (%s): original textures", p->why); break;
    case JHP_NOT_READABLE: snprintf(out, n, "HD textures: pack not readable (%s): original textures", p->why); break;
    default: snprintf(out, n, "HD textures: unknown state"); break;
    }
}

#endif /* JSP_HDPAK_H */
