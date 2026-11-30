// jsp_ghost_build.h -- ENHANCEMENT: ghost creative control, the in-game ghost builder (lane 3, GHOST_CREATIVE_CONTROL_DESIGN 2.4).
// FIRST VERSION (owner ruling 13.S): the types only, so the frozen interfaces of other lanes (jgw::Host::rebuild) compile; the Rebuild row
// stays hidden. NEXT VERSION: jsp_ghost_build.cpp, a C++ port of installer/tools/ghost_build.py (collect, tables, ngrm, idnt, write) that
// gives a byte-identical .jghost (ghost_build_parity_test.sh), on a worker thread with Progress and cancel, .tmp then rename:
//   BuildResult build(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, const jgp::Profile& prof, int character,
//                     const std::string& out_path, Progress* pr);
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace jgb {

struct Progress { std::atomic<int> step{0}, done{0}, total{0}; std::atomic<bool> cancel{false}; };   // 0 read, 1 count, 2 check, 3 done, -1 failed
struct BuildResult { bool ok = false; std::string why, out_path; uint32_t matches = 0; double coverage = 0, top1 = 0, cpu_fill = 0; };

}  // namespace jgb
