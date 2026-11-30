/* refresh_pick_test.c -- host test of toolkit patch 8051 (libs/video/rsx_refresh_pick.h): which display mode REFRESH_MATCH=auto picks
 * for borderless fullscreen, on fake mode lists. No Windows, no GPU. Run by refresh_pick_test.sh. */
#include "rsx_refresh_pick.h"

#include <stdio.h>

static int g_fail = 0, g_checks = 0;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* A mode list: every rate in hz[] at w x h, 32 bpp, plus 60 Hz at two other sizes (a real list has many sizes). */
static int make(rrp_mode* m, unsigned w, unsigned h, const unsigned* hz, int nhz)
{
    int n = 0;
    m[n++] = (rrp_mode){ 1280, 720, 32, 60, 0 };
    for (int i = 0; i < nhz; i++) m[n++] = (rrp_mode){ w, h, 32, hz[i], 0 };
    m[n++] = (rrp_mode){ 800, 600, 32, 60, 0 };
    return n;
}
static unsigned pick(unsigned w, unsigned h, unsigned cur, const unsigned* hz, int nhz)
{
    rrp_mode m[64]; const int n = make(m, w, h, hz, nhz);
    const int k = rrp_pick(m, n, w, h, 32, cur);
    return k < 0 ? 0 : m[k].hz;
}
#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

int main(void)
{
    /* the even test */
    CHECK(rrp_even(60) && rrp_even(120) && rrp_even(240) && rrp_even(90) && rrp_even(180) && rrp_even(360) && rrp_even(30));
    CHECK(rrp_even(59) && rrp_even(119) && rrp_even(239));            /* 59.94 / 119.88 / 239.76 */
    CHECK(!rrp_even(144) && !rrp_even(165) && !rrp_even(75) && !rrp_even(100) && !rrp_even(50) && !rrp_even(170) && !rrp_even(280));
    CHECK(!rrp_even(0) && !rrp_even(1) && !rrp_even(29));
    CHECK(rrp_nominal(59) == 60 && rrp_nominal(120) == 120 && rrp_nominal(239) == 240);

    /* this PC (RTX 5060, 1080p): 60 75 120 144, at 144 -> 120 */
    { const unsigned hz[] = { 60, 75, 120, 144 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 120); }
    /* the owner's laptop, 2560x1600 at 240: already even, kept */
    { const unsigned hz[] = { 60, 120, 165, 240 }; CHECK(pick(2560, 1600, 240, hz, N(hz)) == 0); }
    /* the same laptop set to 165 by its owner -> 120 (never faster than the player set it) */
    { const unsigned hz[] = { 60, 120, 165, 240 }; CHECK(pick(2560, 1600, 165, hz, N(hz)) == 120); }
    /* 165 Hz monitor: 60 100 120 144 165 -> 120 */
    { const unsigned hz[] = { 60, 100, 120, 144, 165 }; CHECK(pick(2560, 1440, 165, hz, N(hz)) == 120); }
    /* 75 Hz office monitor -> 60 */
    { const unsigned hz[] = { 50, 60, 75 }; CHECK(pick(1920, 1080, 75, hz, N(hz)) == 60); }
    /* 60 / 120 / 59 are kept */
    { const unsigned hz[] = { 59, 60, 120, 144 }; CHECK(pick(1920, 1080, 60, hz, N(hz)) == 0); CHECK(pick(1920, 1080, 120, hz, N(hz)) == 0);
      CHECK(pick(1920, 1080, 59, hz, N(hz)) == 0); }
    /* 120 over 119 at the same nominal rate, whatever the order */
    { const unsigned hz[] = { 119, 120, 144 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 120); }
    { const unsigned hz[] = { 120, 119, 144 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 120); }
    /* only the fractional rate offered: it is taken */
    { const unsigned hz[] = { 59, 119, 144 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 119); }
    /* 280 Hz panel run at 144: 240 is offered but faster than the player set; 120 is below -> 120 */
    { const unsigned hz[] = { 60, 120, 144, 240, 280 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 120); }
    /* 280 Hz panel at 280 -> 240 */
    { const unsigned hz[] = { 60, 120, 144, 240, 280 }; CHECK(pick(1920, 1080, 280, hz, N(hz)) == 240); }
    /* 180 Hz is even too (6 refreshes a frame): a 200 Hz panel -> 180 */
    { const unsigned hz[] = { 60, 120, 144, 180, 200 }; CHECK(pick(1920, 1080, 200, hz, N(hz)) == 180); }
    /* 50 Hz desktop, nothing even below: the lowest even one above (60) */
    { const unsigned hz[] = { 50, 60, 120 }; CHECK(pick(1920, 1080, 50, hz, N(hz)) == 60); }
    /* no even rate at this size: keep */
    { const unsigned hz[] = { 75, 144 }; CHECK(pick(1920, 1080, 144, hz, N(hz)) == 0); }
    /* 120 only at another size: never changes the size */
    { rrp_mode m[] = { { 2560, 1440, 32, 144, 0 }, { 1920, 1080, 32, 120, 0 }, { 1920, 1080, 32, 144, 0 } };
      CHECK(rrp_pick(m, 3, 2560, 1440, 32, 144) == -1); }
    /* other colour depth and interlaced modes are skipped; bpp 0 (not known) matches */
    { rrp_mode m[] = { { 1920, 1080, 16, 120, 0 }, { 1920, 1080, 32, 120, 1 }, { 1920, 1080, 32, 60, 0 } };
      CHECK(rrp_pick(m, 3, 1920, 1080, 32, 144) == 2); }
    { rrp_mode m[] = { { 1920, 1080, 0, 120, 0 } }; CHECK(rrp_pick(m, 1, 1920, 1080, 32, 144) == 0); }
    /* rates below 59 (30 Hz TV modes) and above 360 are never picked */
    { const unsigned hz[] = { 30, 144 }; CHECK(pick(3840, 2160, 144, hz, N(hz)) == 0); }
    { const unsigned hz[] = { 390, 400 }; CHECK(pick(1920, 1080, 400, hz, N(hz)) == 0); }
    /* current rate not known (0 / 1 = hardware default), empty or NULL list: keep */
    { const unsigned hz[] = { 60, 120 }; CHECK(pick(1920, 1080, 0, hz, N(hz)) == 0); CHECK(pick(1920, 1080, 1, hz, N(hz)) == 0); }
    CHECK(rrp_pick(NULL, 0, 1920, 1080, 32, 144) == -1);
    { rrp_mode m[1]; CHECK(rrp_pick(m, 0, 1920, 1080, 32, 144) == -1); }
    /* a long list (every size x every rate, as a real driver gives) */
    { static rrp_mode m[600]; int n = 0;
      const unsigned sz[][2] = { { 800, 600 }, { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 } };
      const unsigned hz[] = { 24, 25, 30, 50, 59, 60, 75, 100, 119, 120, 144, 165 };
      for (int s = 0; s < 5; s++) for (int b = 0; b < 2; b++) for (int i = 0; i < N(hz); i++)
          m[n++] = (rrp_mode){ sz[s][0], sz[s][1], b ? 32u : 8u, hz[i], 0 };
      const int k = rrp_pick(m, n, 2560, 1440, 32, 165);
      CHECK(k >= 0 && m[k].hz == 120 && m[k].w == 2560 && m[k].bpp == 32); }

    printf("%d checks, %d failed\nRESULT: %s\n", g_checks, g_fail, g_fail ? "FAILED" : "ok");
    return g_fail ? 1 : 0;
}
