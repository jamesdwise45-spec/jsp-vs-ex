// Host test of the disc-locked HD texture pack reader (installer/port/jsp/jsp_hdpak.h) and its builder (tools/hdtex/build_pack.py).
// Windows only (the reader uses CNG). No game, no GPU, no game data: the "disc" is a scratch folder of fake CPK files.
//   hdpak_test.exe vectors                                   CNG SHA-256 / HKDF (RFC 5869) / AES-256-GCM (GCM spec case 16), nonces
//   hdpak_test.exe packs SCRATCH PYTHON BUILD_PACK_PY        synthetic packs: ok, wrong disc, other size, region missing, truncated /
//                                                            missing volume, damaged header and blob, two regions, not installed
//   hdpak_test.exe nocrypto SCRATCH                          as if bcrypt.dll were missing: "pack not readable" (run after `packs`)
// installer/tools/hdpak_test.sh runs all three.
#include "../port/jsp/jsp_hdpak.h"
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static std::vector<uint8_t> hex(const char* s)
{
    std::vector<uint8_t> v;
    for (; s[0] && s[1]; s += 2) { unsigned x; std::sscanf(s, "%2x", &x); v.push_back((uint8_t)x); }
    return v;
}
static std::string tohex(const uint8_t* p, size_t n) { std::string s; char b[3]; for (size_t i = 0; i < n; i++) { std::snprintf(b, 3, "%02x", p[i]); s += b; } return s; }

static bool write_file(const std::string& p, const std::vector<uint8_t>& d)
{
    FILE* f = std::fopen(p.c_str(), "wb"); if (!f) return false;
    const bool ok = std::fwrite(d.data(), 1, d.size(), f) == d.size(); std::fclose(f); return ok;
}
static std::vector<uint8_t> read_file(const std::string& p)
{
    std::vector<uint8_t> d; FILE* f = std::fopen(p.c_str(), "rb"); if (!f) return d;
    std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
    d.resize((size_t)n); if (n > 0 && std::fread(d.data(), 1, (size_t)n, f) != (size_t)n) d.clear(); std::fclose(f); return d;
}
static void mkdirs(const std::string& p)
{
    std::string cur;
    for (size_t i = 0; i <= p.size(); i++) {
        if (i == p.size() || p[i] == '\\' || p[i] == '/') { if (!cur.empty() && cur.back() != ':') CreateDirectoryA(cur.c_str(), NULL); }
        if (i < p.size()) cur += p[i];
    }
}
static uint32_t s_rng = 12345;
static uint8_t rnd8() { s_rng = s_rng * 1664525u + 1013904223u; return (uint8_t)(s_rng >> 24); }

// ---- vectors ------------------------------------------------------------------------------------------------------------------
static void vectors()
{
    CHECK(jhp_cng());
    uint8_t d[32];
    CHECK(jhp_sha256("abc", 3, d) && tohex(d, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(jhp_sha256("", 0, d) && tohex(d, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    {   // RFC 4231 test case 2 (HMAC-SHA256, key "Jefe")
        CHECK(jhp_hmac((const uint8_t*)"Jefe", 4, "what do ya want for nothing?", 28, d)
              && tohex(d, 32) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    }
    {   // RFC 5869 test case 1 (HKDF-SHA256)
        std::vector<uint8_t> ikm(22, 0x0b), salt = hex("000102030405060708090a0b0c"), info = hex("f0f1f2f3f4f5f6f7f8f9");
        uint8_t okm[42];
        CHECK(jhp_hkdf(salt.data(), salt.size(), ikm.data(), ikm.size(), info.data(), info.size(), okm, 42)
              && tohex(okm, 42) == "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
        // RFC 5869 test case 3 (no salt, no info)
        CHECK(jhp_hkdf(NULL, 0, ikm.data(), ikm.size(), NULL, 0, okm, 42)
              && tohex(okm, 42) == "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
    }
    {   // GCM spec test case 16 (AES-256, 60-byte plaintext, 20-byte AAD, 96-bit IV)
        std::vector<uint8_t> k = hex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
        std::vector<uint8_t> iv = hex("cafebabefacedbaddecaf888"), aad = hex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
        std::vector<uint8_t> ct = hex("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662");
        std::vector<uint8_t> tag = hex("76fc6ece0f4e1768cddf8853bb2d551b");
        std::vector<uint8_t> pt(ct.size());
        CHECK(jhp_gcm_open(k.data(), iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag.data(), pt.data())
              && tohex(pt.data(), pt.size()) == "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
        tag[3] ^= 1;   CHECK(!jhp_gcm_open(k.data(), iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag.data(), pt.data()));
        tag[3] ^= 1; aad[0] ^= 1; CHECK(!jhp_gcm_open(k.data(), iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag.data(), pt.data()));
        aad[0] ^= 1; ct[10] ^= 1; CHECK(!jhp_gcm_open(k.data(), iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag.data(), pt.data()));
        ct[10] ^= 1; k[0] ^= 1;  CHECK(!jhp_gcm_open(k.data(), iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag.data(), pt.data()));
    }
    {   // nonces: build id prefix + chunk index; the index's own; never equal for 100k chunks of one pack
        uint8_t bid[16]; for (int i = 0; i < 16; i++) bid[i] = (uint8_t)(0xA0 + i);
        uint8_t a[12], b[12];
        jhp_nonce(bid, 0, a); CHECK(tohex(a, 12) == "a0a1a2a30000000000000000");
        jhp_nonce(bid, 0x0102030405060708ull, a); CHECK(tohex(a, 12) == "a0a1a2a30807060504030201");
        jhp_nonce(bid, UINT64_MAX, a); CHECK(tohex(a, 12) == "a0a1a2a3ffffffffffffffff");
        bool distinct = true;
        for (uint64_t i = 0; i < 100000 && distinct; i++) { jhp_nonce(bid, i, a); jhp_nonce(bid, i + 1, b); if (!memcmp(a, b, 12)) distinct = false;
                                                            uint8_t c[12]; jhp_nonce(bid, UINT64_MAX, c); if (!memcmp(a, c, 12)) distinct = false; }
        CHECK(distinct);
    }
    CHECK(jhp_crc32((const uint8_t*)"123456789", 9) == 0xCBF43926u);
}

// ---- synthetic inputs --------------------------------------------------------------------------------------------------------
static std::vector<uint8_t> sfo(const char* title)
{
    // PSF: header 20 B, one index entry 16 B, key table "TITLE_ID\0" (pad to 4), data (16 B, utf8)
    std::vector<uint8_t> b(20 + 16 + 12 + 16, 0);
    memcpy(&b[0], "\0PSF", 4); b[4] = 1; b[5] = 1;
    auto w32 = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) b[o + k] = (uint8_t)(v >> (8 * k)); };
    w32(8, 36); w32(12, 48); w32(16, 1);
    b[20] = 0; b[22] = 4; b[23] = 2; w32(24, (uint32_t)strlen(title) + 1); w32(28, 16); w32(32, 0);
    memcpy(&b[36], "TITLE_ID", 8);
    memcpy(&b[48], title, strlen(title));
    return b;
}
static const char* kCpk[3] = { "partition_op_character_ps3.cpk", "partition_op_map_ps3.cpk", "partition_op_progress_ps3.cpk" };
static void make_disc(const std::string& root, const char* title, uint32_t seed)
{
    mkdirs(root + "\\PS3_GAME\\USRDIR\\data\\PS3");
    CHECK(write_file(root + "\\PS3_GAME\\PARAM.SFO", sfo(title)));
    s_rng = seed;
    const size_t sizes[3] = { 3u << 20, (5u << 20) + 4321, (2u << 20) + 77 };
    for (int i = 0; i < 3; i++) {
        std::vector<uint8_t> d(sizes[i]); for (auto& x : d) x = rnd8();
        memcpy(d.data(), "CPK ", 4);
        CHECK(write_file(root + "\\PS3_GAME\\USRDIR\\data\\PS3\\" + kCpk[i], d));
    }
}
static std::string cpk(const std::string& root, int i) { return root + "\\PS3_GAME\\USRDIR\\data\\PS3\\" + kCpk[i]; }
static std::vector<uint8_t> dds(uint32_t w, uint32_t h, uint32_t dxgi, size_t payload, uint32_t seed)
{
    std::vector<uint8_t> b(148 + payload, 0);
    auto w32 = [&](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) b[o + k] = (uint8_t)(v >> (8 * k)); };
    memcpy(&b[0], "DDS ", 4); w32(4, 124); w32(8, 0x1007); w32(12, h); w32(16, w); w32(28, 1); w32(76, 32); w32(80, 4);
    memcpy(&b[84], "DX10", 4); w32(128, dxgi); w32(132, 3); w32(140, 1);
    s_rng = seed; for (size_t i = 148; i < b.size(); i++) b[i] = rnd8();
    return b;
}
struct Tex { std::string key; std::vector<uint8_t> file; };

static int run(const std::string& cmd)
{
    std::printf("  $ %s\n", cmd.c_str()); std::fflush(stdout);
    std::string c = "\"" + cmd + "\"";   // cmd.exe /c strips one pair of quotes
    return std::system(c.c_str());
}
static void copy_dir_files(const std::string& from, const std::string& to)
{
    mkdirs(to);
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) CopyFileA((from + "\\" + fd.cFileName).c_str(), (to + "\\" + fd.cFileName).c_str(), FALSE); }
    while (FindNextFileA(h, &fd));
    FindClose(h);
}
static std::string status(const jhp_pack& p) { char s[300]; jhp_status_line(&p, p.state, s, sizeof s); return s; }

static void packs(const std::string& sc, const std::string& py, const std::string& builder)
{
    const std::string disc = sc + "\\disc_us", disc_eu = sc + "\\disc_eu", ddsdir = sc + "\\dds", out = sc + "\\pack", out2 = sc + "\\pack2";
    make_disc(disc, "BLUS31519", 1);
    make_disc(disc_eu, "BLES02136", 2);
    mkdirs(ddsdir);
    std::vector<Tex> tex = {
        { "0123456789abcdef_256x256_88", dds(1024, 1024, 98, 9000, 11) },
        { "00000000000000ff_128x64_86", dds(256, 128, 71, 7000, 12) },
        { "fedcba9876543210_64x64_85", dds(256, 256, 28, 12000, 13) },
        { "15ba2cd1a538bab8_256x220_88", dds(1024, 880, 98, 5000, 14) },
        { "7cf091666d590384_256x220_88", dds(1024, 880, 77, 100, 15) },
    };
    std::string csv = "key,w,h,fmt,class\n";
    const char* cls[5] = { "fighter", "stage", "menu", "hud", "effect" };
    for (size_t i = 0; i < tex.size(); i++) { CHECK(write_file(ddsdir + "\\" + tex[i].key + ".dds", tex[i].file)); csv += tex[i].key + ",0,0,0," + cls[i] + "\n"; }
    csv += "1111111111111111_8x8_86,8,8,86,menu\n";   // a row without a file: skipped
    CHECK(write_file(sc + "\\classes.csv", std::vector<uint8_t>(csv.begin(), csv.end())));
    const std::string common = "\"" + py + "\" \"" + builder + "\" --dds \"" + ddsdir + "\" --classes \"" + sc + "\\classes.csv\" --ranges 4 --range-len 65536"
                               " --seed hdpak-test --version 1.2.3";
    // the builder's guards: --seed only for this test (a seeded CEK would repeat (key, nonce) between packs), the reader's limits
    _putenv("JSP_HDPAK_TEST=");
    CHECK(run(common + " --out \"" + sc + "\\pack_seed\" --region \"BLUS31519=" + disc + "\"") != 0);
    CHECK(GetFileAttributesA((sc + "\\pack_seed").c_str()) == INVALID_FILE_ATTRIBUTES);
    _putenv("JSP_HDPAK_TEST=1");
    CHECK(run(common + " --out \"" + sc + "\\pack_lim\" --region \"BLUS31519=" + disc + "\" --ranges 256") != 0);
    CHECK(run(common + " --out \"" + sc + "\\pack_lim\" --region \"BLUS31519=" + disc + "\" --range-len 2097152") != 0);
    CHECK(run(common + " --out \"" + sc + "\\pack_lim\" --region \"BLUS31519=" + disc + "\" --range-len 1000") != 0);
    CHECK(run(common + " --out \"" + sc + "\\pack_lim\" --region \"BLUS31519=" + disc + "\" --files ../outside.bin") != 0);
    CHECK(run(common + " --out \"" + sc + "\\pack_lim\" --region \"BLUS31519=" + disc + "\" --ranges 30 --range-len 1048576") != 0);   // 90 MiB > 64
    CHECK(GetFileAttributesA((sc + "\\pack_lim").c_str()) == INVALID_FILE_ATTRIBUTES);
    // pack 1: US only, small volumes (several volumes)
    CHECK(run(common + " --volume-max 20000 --out \"" + out + "\" --region \"BLUS31519=" + disc + "\"") == 0);
    // pack 2: US + EU, one volume
    CHECK(run(common + " --out \"" + out2 + "\" --region \"BLUS31519=" + disc + "\" --region \"BLES02136=" + disc_eu + "\"") == 0);
    CHECK(GetFileAttributesA((out + "\\jsphd-1.2.3.pak.001").c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesA((out + "\\jsphd-1.2.3.sha256").c_str()) != INVALID_FILE_ATTRIBUTES);
    {   // the builder refuses a DDS without a class row, and a non-key name
        const std::string bad = sc + "\\dds_bad"; copy_dir_files(ddsdir, bad);
        CHECK(write_file(bad + "\\2222222222222222_16x16_86.dds", dds(32, 32, 71, 64, 3)));
        CHECK(run(common + " --out \"" + sc + "\\pack_bad\" --region \"BLUS31519=" + disc + "\" --dds \"" + bad + "\"") != 0);
    }

    jhp_pack p;
    // 1. the right disc: on, every blob decrypts to its file, keys sorted
    CHECK(jhp_open(&p, out.c_str(), disc.c_str(), NULL) == JHP_ON);
    std::printf("  %s\n", status(p).c_str());
    CHECK(p.count == tex.size() && p.nvol >= 2 && p.ver[0] == 1 && p.ver[1] == 2 && p.ver[2] == 3 && !strcmp(p.title, "BLUS31519"));
    CHECK(status(p).find("HD textures: on (pack 1.2.3, 2x+4x, 5 textures, disc BLUS31519)") == 0);
    {
        uint64_t prev = 0; int got = 0;
        for (uint32_t i = 0; i < p.count; i++) {
            uint64_t hs; uint32_t w, h, f; int c; jhp_entry(&p, i, &hs, &w, &h, &f, &c);
            CHECK(i == 0 || hs >= prev); prev = hs;
            char nm[64]; std::snprintf(nm, sizeof nm, "%016llx_%ux%u_%02x", (unsigned long long)hs, w, h, f);
            for (const Tex& t : tex) if (t.key == nm) {
                uint8_t* b = NULL; size_t n = 0; const char* why = "";
                CHECK(jhp_load(&p, i, &b, &n, &why) && n == t.file.size() && !memcmp(b, t.file.data(), n));
                free(b); got++;
                if (t.key == "0123456789abcdef_256x256_88") CHECK(c == 1);
                if (t.key == "fedcba9876543210_64x64_85") CHECK(c == 4);
            }
        }
        CHECK(got == (int)tex.size());
    }
    jhp_close(&p);
    // the title from the caller wins over PARAM.SFO
    CHECK(jhp_open(&p, out.c_str(), disc.c_str(), "BLUS31519") == JHP_ON); jhp_close(&p);

    // 2. wrong disc: a copy with one byte changed inside the first range (the CPK header)
    const std::string wrong = sc + "\\disc_wrong";
    make_disc(wrong, "BLUS31519", 1);
    { std::vector<uint8_t> d = read_file(cpk(wrong, 1)); d[100] ^= 0x01; CHECK(write_file(cpk(wrong, 1), d)); }
    CHECK(jhp_open(&p, out.c_str(), wrong.c_str(), NULL) == JHP_DISC_NOT_MATCHED);
    std::printf("  %s\n", status(p).c_str());
    CHECK(status(p).find("HD textures: disc not matched (BLUS31519): original textures") == 0);
    CHECK(p.index == NULL && p.nvol == 0);
    // a file of another size
    { std::vector<uint8_t> d = read_file(cpk(wrong, 1)); d[100] ^= 0x01; d.push_back(0); CHECK(write_file(cpk(wrong, 1), d)); }
    CHECK(jhp_open(&p, out.c_str(), wrong.c_str(), NULL) == JHP_DISC_NOT_MATCHED && strstr(p.why, "another size"));
    // a missing file
    make_disc(wrong, "BLUS31519", 1); DeleteFileA(cpk(wrong, 2).c_str());
    CHECK(jhp_open(&p, out.c_str(), wrong.c_str(), NULL) == JHP_DISC_NOT_MATCHED && strstr(p.why, "missing"));
    // the EU disc's files under the US title
    CHECK(jhp_open(&p, out2.c_str(), disc_eu.c_str(), "BLUS31519") == JHP_DISC_NOT_MATCHED);

    // 3. region missing: the EU disc and a US-only pack
    CHECK(jhp_open(&p, out.c_str(), disc_eu.c_str(), NULL) == JHP_REGION_MISSING);
    std::printf("  %s\n", status(p).c_str());
    CHECK(status(p).find("HD textures: region missing (BLES02136 is not in this pack)") == 0);
    CHECK(jhp_open(&p, out.c_str(), sc.c_str(), NULL) == JHP_REGION_MISSING && !strcmp(p.title, "unknown"));   // no PARAM.SFO
    // two regions: both discs open the same pack
    CHECK(jhp_open(&p, out2.c_str(), disc.c_str(), NULL) == JHP_ON && p.nvol == 1); { uint8_t a[32]; memcpy(a, p.cek, 32); jhp_close(&p);
    CHECK(jhp_open(&p, out2.c_str(), disc_eu.c_str(), NULL) == JHP_ON && !memcmp(a, p.cek, 32)); jhp_close(&p); }

    // 4. truncated and missing volumes
    const std::string tr = sc + "\\pack_trunc"; copy_dir_files(out, tr);
    {
        int last = 0; for (int i = 1; i < 32; i++) { char v[16]; std::snprintf(v, sizeof v, ".pak.%03d", i); if (GetFileAttributesA((tr + "\\jsphd-1.2.3" + v).c_str()) != INVALID_FILE_ATTRIBUTES) last = i; }
        char v[16]; std::snprintf(v, sizeof v, ".pak.%03d", last);
        std::vector<uint8_t> d = read_file(tr + "\\jsphd-1.2.3" + v); d.pop_back(); CHECK(write_file(tr + "\\jsphd-1.2.3" + v, d));
        CHECK(jhp_open(&p, tr.c_str(), disc.c_str(), NULL) == JHP_DAMAGED && strstr(p.why, "truncated"));
        std::printf("  %s\n", status(p).c_str());
        DeleteFileA((tr + "\\jsphd-1.2.3" + v).c_str());
        CHECK(jhp_open(&p, tr.c_str(), disc.c_str(), NULL) == JHP_DAMAGED && strstr(p.why, "missing"));
        std::printf("  %s\n", status(p).c_str());
    }
    // 5. damaged header (crc), too new, damaged blob (that key fails, the others load)
    const std::string hd = sc + "\\pack_hdr"; copy_dir_files(out, hd);
    {
        std::vector<uint8_t> d = read_file(hd + "\\jsphd-1.2.3.pak.000"); d[30] ^= 1; CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
        CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_DAMAGED && strstr(p.why, "header"));
        d[30] ^= 1; d[10] = 9; CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
        CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_TOO_NEW);
        std::printf("  %s\n", status(p).c_str());
        d[10] = 1; CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
        CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_ON);
        // flip one byte inside the first blob of volume 000
        uint32_t victim = UINT32_MAX;
        for (uint32_t i = 0; i < p.count; i++) if (jhp_u16(p.index + i * JHP_ENT + 16) == 0) { victim = i; break; }
        CHECK(victim != UINT32_MAX);
        if (victim != UINT32_MAX) {
            const uint64_t off = jhp_u64(p.index + victim * JHP_ENT + 24);
            jhp_close(&p);
            d[(size_t)off + 200] ^= 0x80; CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
            CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_ON);
            uint8_t* b = NULL; size_t n = 0; const char* why = "";
            CHECK(!jhp_load(&p, victim, &b, &n, &why) && b == NULL && strstr(why, "bad tag"));
            int ok = 0; for (uint32_t i = 0; i < p.count; i++) if (i != victim && jhp_load(&p, i, &b, &n, &why)) { free(b); ok++; }
            CHECK(ok == (int)p.count - 1);
            jhp_close(&p);
        }
        // the index's tag
        std::vector<uint8_t> d2 = read_file(out + "\\jsphd-1.2.3.pak.000");
        const uint64_t ioff = jhp_u64(&d2[64]); d2[(size_t)ioff + 5] ^= 1; CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d2));
        CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_DAMAGED && strstr(p.why, "index"));
    }
    // 5b. a hostile region table (it is not authenticated): a file path that leaves the disc root is never opened
    {
        std::vector<uint8_t> d0 = read_file(out + "\\jsphd-1.2.3.pak.000");
        const size_t path = (size_t)jhp_u64(&d0[48]) + 108 + 1 + 2;   // region 0: fixed part, n_files, path_len
        CHECK(!memcmp(&d0[path], "PS3_GAME/", 9));
        CHECK(jhp_path_ok("PS3_GAME/USRDIR/x.cpk", 21) && jhp_path_ok("a/..b", 5) && !jhp_path_ok("a/../b", 6) && !jhp_path_ok("..", 2)
              && !jhp_path_ok("/x", 2) && !jhp_path_ok("a\\b", 3) && !jhp_path_ok("C:x", 3) && !jhp_path_ok("a\nb", 3));
        const char* bad[4] = { "../_GAME/", "PS3_GAME\\", "C:/_GAME/", "/S3_GAME/" };
        for (const char* b : bad) {
            std::vector<uint8_t> d = d0; memcpy(&d[path], b, 9); CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
            CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_DAMAGED && strstr(p.why, "region"));
        }
        // a range length over 1 MiB (the start-up read bound) in the first range of the first file
        std::vector<uint8_t> d = d0;
        const size_t pl = jhp_u16(&d0[path - 2]), r0 = path + pl + 9;   // size u64, n_ranges u8, then (offset u64, length u32)
        d[r0 + 8 + 2] = 0x20;   // length 0x00200000 + the low bytes = over 2 MiB
        CHECK(write_file(hd + "\\jsphd-1.2.3.pak.000", d));
        CHECK(jhp_open(&p, hd.c_str(), disc.c_str(), NULL) == JHP_DAMAGED);
    }
    // 6. not installed: no folder, an empty folder
    CHECK(jhp_open(&p, (sc + "\\nope").c_str(), disc.c_str(), NULL) == JHP_NOT_INSTALLED);
    mkdirs(sc + "\\empty");
    CHECK(jhp_open(&p, (sc + "\\empty").c_str(), disc.c_str(), NULL) == JHP_NOT_INSTALLED);
    CHECK(status(p) == "HD textures: not installed");
    // 7. many threads loading at once
    CHECK(jhp_open(&p, out.c_str(), disc.c_str(), NULL) == JHP_ON);
    {
        struct T { static DWORD WINAPI f(LPVOID a) { jhp_pack* q = (jhp_pack*)a; LONG bad = 0;
            for (int r = 0; r < 50; r++) for (uint32_t i = 0; i < q->count; i++) { uint8_t* b; size_t n; const char* w; if (jhp_load(q, i, &b, &n, &w)) free(b); else bad++; }
            return (DWORD)bad; } };
        HANDLE th[4]; for (auto& t : th) t = CreateThread(NULL, 0, T::f, &p, 0, NULL);
        WaitForMultipleObjects(4, th, TRUE, 60000);
        for (auto& t : th) { DWORD c = 1; GetExitCodeThread(t, &c); CHECK(c == 0); CloseHandle(t); }
    }
    jhp_close(&p);
}

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "vectors";
    if (mode == "vectors") vectors();
    else if (mode == "packs" && argc > 4) { mkdirs(argv[2]); vectors(); packs(argv[2], argv[3], argv[4]); }
    else if (mode == "nocrypto" && argc > 2) {
        s_jhp_no_crypto = 1;
        jhp_pack p;
        CHECK(jhp_open(&p, (std::string(argv[2]) + "\\pack").c_str(), (std::string(argv[2]) + "\\disc_us").c_str(), NULL) == JHP_NOT_READABLE);
        std::printf("  %s\n", status(p).c_str());
        CHECK(status(p).find("HD textures: pack not readable") == 0);
        CHECK(jhp_open(&p, (std::string(argv[2]) + "\\nope").c_str(), NULL, NULL) == JHP_NOT_INSTALLED);   // no pack: still "not installed"
    } else { std::printf("usage: hdpak_test vectors | packs SCRATCH PYTHON BUILD_PACK_PY | nocrypto SCRATCH\n"); return 2; }
    std::printf("hdpak_test %s: %d/%d checks passed\n", mode.c_str(), g_n - g_fail, g_n);
    return g_fail ? 1 : 0;
}
