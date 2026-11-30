// jsp_ghost_build.h -- ENHANCEMENT (opt-in, off until used): ghost creative control, the in-game ghost builder (lane 3,
// GHOST_CREATIVE_CONTROL_DESIGN 2.4). jsp_ghost_build.cpp is a C++ port of installer/tools/ghost_build.py's build path for a player's own
// recordings (the "pad" source: the recorded slot's pad, as `ghost_build.py build --source pad`): read, move map, decisions, strings,
// actions, keys, held-out check, n-gram, idnt, write. For the same recordings and options it writes a .jghost BYTE-IDENTICAL to the
// Python builder's (installer/tools/ghost_build_parity_test.sh), so a ghost rebuilt in game and one the owner rebuilds from the same
// files match.
//
// v1 (owner, 2026-11-30: "can you try to make it right now?"): the selection is "all my recordings for this character" (jgp::RecInfo
// own_side() and my_char() == character); filters and weights are the next version. build() runs where it is called: the glue runs it
// on a worker thread (Job below), only while paused or in menus, polls Progress for the notice window and sets cancel on Circle. The file
// is written to <out>.part and then renamed over <out>, so a cancel or a failure keeps the old ghost.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "jsp_ghost_profile.h"   // jgp::Profile, jgp::Selection
#include "jsp_ghost_reclist.h"   // jgp::RecInfo

namespace jgb {

struct Progress { std::atomic<int> step{0}, done{0}, total{0}; std::atomic<bool> cancel{false}; };   // 0 read, 1 count, 2 check, 3 done, -1 failed
struct BuildResult { bool ok = false; std::string why, out_path; uint32_t matches = 0; double coverage = 0, top1 = 0, cpu_fill = 0; };

// The builder's switches (additive, L.5 lane 3b). Each one mirrors a ghost_build.py build option; the defaults are build()'s v1 choices.
struct Options {
    std::string alias = "anonymous";   // --alias (header; jgh::alias_ok or "anonymous")
    int level = 4;                     // --level
    bool house = false, share = false, credit = false;   // --house, --share-agreed, --credit-alias
    bool eval = true, strings = true, ngram = true;      // --no-eval, --no-strings, --no-ngram
    int format = 2;                    // --format (2: the idnt identity section)
    std::string ghost_id;              // --ghost-id (32 hex); "" = a new random id
    int ghost_version = 1;             // --ghost-version
    std::string parent;                // --parent (64 hex, the parent version's body SHA-256; version 2+)
    std::string creator;               // --creator (16 hex)
    int avatar_char = -1, avatar_costume = 0;   // --avatar-char (-1 = the character), --avatar-costume
    bool in_game = true;               // --in-game: idnt flag "built in game" (2) instead of "owner tool" (4)
    int64_t created = -1;              // --created (Unix s); -1 = now
};

// The port itself: build from these files, in this order (the Python builder's argument order), and write `out` (.part, then rename).
// `data` (optional) receives the file bytes. Used by build() and by the parity test's command line (JSP_GHOST_BUILD_MAIN).
BuildResult build_files(const std::vector<std::string>& files, int character, const Options& o, const std::string& out, Progress* pr,
                        std::vector<uint8_t>* data = nullptr);

// The frozen L.2 call: the player's own recordings of `character` among `recs` (sorted by file name), alias and icon from the profile
// (name, icon_char / icon_costume), a new ghost id. sel is the v1 "all my recordings" (its filters are the next version).
BuildResult build(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, const jgp::Profile& prof, int character,
                  const std::string& out_path, Progress* pr);
// The same with the identity to keep (additive): a rebuild of the player's own ghost passes its ghost id, version + 1 and the old body
// SHA-256 as parent, so the ghost keeps its identity.
BuildResult build(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, const jgp::Profile& prof, int character,
                  const std::string& out_path, Progress* pr, const Options& o);
// The files build() takes from recs (own side, this character), sorted by file name.
std::vector<std::string> pick_files(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, int character);

// A build on its own thread (the glue's Rebuild row): start() once, poll running() / progress(), cancel() on Circle, result() when done.
class Job {
public:
    Job() = default;
    Job(const Job&) = delete; Job& operator=(const Job&) = delete;
    ~Job() { cancel(); join(); }
    bool start(std::vector<jgp::RecInfo> recs, jgp::Selection sel, jgp::Profile prof, int character, std::string out_path, Options o = Options());
    bool running() const { return run_.load(); }
    bool started() const { return started_; }
    Progress& progress() { return pr_; }
    void cancel() { pr_.cancel = true; }
    BuildResult result() { std::lock_guard<std::mutex> lk(mu_); return res_; }
    void join() { if (th_.joinable()) th_.join(); }
private:
    Progress pr_;
    std::thread th_;
    std::atomic<bool> run_{false};
    bool started_ = false;
    std::mutex mu_;
    BuildResult res_;
};

}  // namespace jgb
