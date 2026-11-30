Test-only stand-ins for the lane 1-4 headers of the ghost creative-control feature (jsp_ghost_stats.h,
jsp_ghost_advice.h, jsp_ghost_profile.h, jsp_ghost_reclist.h, jsp_ghost_build.h, jsp_ghost_drill.h), with the frozen signatures of
GHOST_CREATIVE_CONTROL_DESIGN.md L.2 (and lane 1's additive L.5 fields). stubs.sh copies one into a temp folder under its real name
ONLY when
the lane's branch is not in this checkout either and the real header is not in installer/port/jsp yet, so the real one always wins once it lands. Never used by the port build.
