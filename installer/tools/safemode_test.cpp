// Host test of installer/port/jsp/jsp_safemode.h: step, arming, the 10-second watch, the settings file edit, the note. No game, no GPU.
#include "../port/jsp/jsp_safemode.h"
#include <cstdio>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jpsm;

// feeds `secs` seconds at `fps`, 10 calls a second (the pad tick); returns the second (1-based) on which the watch fired, 0 = never
static int run(Watch& w, uint64_t& t, uint32_t& flips, int secs, double fps, bool fight)
{
    int fired_at = 0;
    for (int s = 0; s < secs; s++)
        for (int k = 0; k < 10; k++) {
            t += 100; flips += 0;
            const uint32_t f = flips + (uint32_t)(fps * (k + 1) / 10.0);
            if (w.feed(t, f, fight) && !fired_at) fired_at = s + 1;
            if (k == 9) flips = f;
        }
    return fired_at;
}

int main()
{
    CHECK(step_down("3") == "2" && step_down("2") == "1" && step_down("1").empty() && step_down("4") == "3");
    CHECK(step_down("2.5") == "2" && step_down("1.5") == "1" && step_down("1.25") == "1");
    CHECK(step_down("").empty() && step_down("x").empty() && step_down("0").empty() && step_down("2x").empty());
    CHECK(armed("1", "2") && armed("1", "3"));
    CHECK(!armed("1", "1") && !armed(nullptr, "2") && !armed("0", "2") && !armed("1", nullptr) && !armed("", "2"));

    {   // 30 fps: never; 20 fps after the grace: fires on the 10th low second
        Watch w; uint64_t t = 1000; uint32_t fl = 0;
        CHECK(run(w, t, fl, 60, 30.0, true) == 0);
        Watch w2; t = 1000; fl = 0;
        const int at = run(w2, t, fl, 30, 20.0, true);
        CHECK(at >= 15 && at <= 17);   // 5 s grace, the window that straddles it, then 10 low seconds
        CHECK(w2.fired && !w2.feed(t + 5000, fl + 10, true));   // once only
    }
    {   // 26 fps counts as low, 27 does not
        Watch w; uint64_t t = 1000; uint32_t fl = 0;
        CHECK(run(w, t, fl, 40, 27.0, true) == 0);
        Watch w2; t = 1000; fl = 0;
        CHECK(run(w2, t, fl, 40, 26.0, true) > 0);
    }
    {   // a good second in the middle starts the count again
        Watch w; uint64_t t = 1000; uint32_t fl = 0;
        CHECK(run(w, t, fl, 6, 30.0, true) == 0);   // grace over
        CHECK(run(w, t, fl, 9, 20.0, true) == 0);
        CHECK(run(w, t, fl, 1, 30.0, true) == 0);
        CHECK(run(w, t, fl, 9, 20.0, true) == 0);
        CHECK(run(w, t, fl, 3, 20.0, true) > 0);
    }
    {   // menus and loading never count, and leaving the fight restarts the grace
        Watch w; uint64_t t = 1000; uint32_t fl = 0;
        CHECK(run(w, t, fl, 120, 5.0, false) == 0);
        CHECK(run(w, t, fl, 4, 10.0, true) == 0);    // inside the grace
        CHECK(run(w, t, fl, 1, 10.0, false) == 0);   // back to a menu
        CHECK(run(w, t, fl, 14, 10.0, true) == 0);   // grace again, then 9 low seconds at most
        CHECK(run(w, t, fl, 3, 10.0, true) > 0);
    }
    {   // the flip counter wrapping does not make a huge FPS
        Watch w; uint64_t t = 1000; uint32_t fl = 0xFFFFFF00u;
        CHECK(run(w, t, fl, 30, 20.0, true) > 0);
    }
    {   // the settings file: only an automatic RES_SCALE equal to the running one changes; other lines kept
        std::string why, text = "# Written by the J-Stars launcher.\r\nRES_SCALE=2\r\nRES_SCALE_AUTO=1\r\nFOO=bar\r\n";
        CHECK(apply(text, "2", "1", why));
        CHECK(text == "# Written by the J-Stars launcher.\r\nRES_SCALE=1\r\nRES_SCALE_AUTO=1\r\nFOO=bar\r\nRES_SCALE_SAFE_FROM=2\r\n");
        std::string chosen = "RES_SCALE=2\nFOO=bar\n", c0 = chosen;
        CHECK(!apply(chosen, "2", "1", why) && chosen == c0 && why.find("player chose") != std::string::npos);
        std::string moved = "RES_SCALE=3\nRES_SCALE_AUTO=1\n", m0 = moved;
        CHECK(!apply(moved, "2", "1", why) && moved == m0);   // changed meanwhile (another start, the window)
        std::string off = "RES_SCALE=2\nRES_SCALE_AUTO=0\n", o0 = off;
        CHECK(!apply(off, "2", "1", why) && off == o0);
        std::string low = "RES_SCALE=1\nRES_SCALE_AUTO=1\n", l0 = low;
        CHECK(!apply(low, "1", "", why) && low == l0);
    }
    {   // the in-game page: choosing a resolution drops the automatic marks
        jps::Model m; m.f = jps::File::parse("RES_SCALE=2\nRES_SCALE_AUTO=1\nRES_SCALE_SAFE_FROM=3\nFOO=bar\n");
        m.set_index(*jps::find_item("RES_SCALE"), 3);
        std::string v;
        CHECK(m.f.get("RES_SCALE", v) && v == "2" && !m.f.get("RES_SCALE_AUTO", v) && !m.f.get("RES_SCALE_SAFE_FROM", v) && m.f.get("FOO", v));
        jps::Model m2; m2.f = jps::File::parse("RES_SCALE=2\nRES_SCALE_AUTO=1\n");
        m2.set_index(*jps::find_item("SHADOW_SCALE"), 1);
        CHECK(m2.f.get("RES_SCALE_AUTO", v) && v == "1");   // another item leaves it
    }
    {
        std::string a, b; notice("2", "1", a, b);
        CHECK(a.find("27 FPS") != std::string::npos && b.find("720p") != std::string::npos && b.find("1440p") != std::string::npos);
        CHECK(a.size() < 80 && b.size() < 80);
    }
    std::printf("%s (%d failures)\n", fails ? "FAILED" : "safemode: all checks passed", fails);
    return fails ? 1 : 0;
}
