// jsp_ghost_reclist.h -- ENHANCEMENT: ghost creative control, the player's recording list (lane 3, GHOST_CREATIVE_CONTROL_DESIGN 2.1).
// FIRST VERSION (owner ruling 13.S): the type only, so the frozen interfaces of other lanes (jgw::Host::recordings) compile. NEXT VERSION:
// std::vector<RecInfo> scan_headers(const std::vector<std::string>& files) reads the '#' header lines of run\ghost_rec\*.csv (date,
// characters, stage, local slot, # player tags, # online 1, # side opponent, time limit) and the last row (length, result).
#pragma once
#include <cstdint>
#include <string>

namespace jgp {

struct RecInfo {
    std::string file;                  // file name only (recordings are private: never a full path in a log)
    uint32_t day = 0;                  // YYYYMMDD (lane 1's convention)
    int chars[4] = { -1, -1, -1, -1 }, local = 0, stage = -1, secs = 0;
    bool online = false, opp_side = false, vs_human = false;
    std::string tag;                   // the local slot's "# player" tag, "" none
};

}  // namespace jgp
