"""Source guard (rolling review G1, test16): every wrapper of the save manager update func_0014E898 installs through
jsp_hook_chain, so they chain (Unlock everything, the roster's owned bits, Ghost Training's no-rewards guard) instead of the
last one replacing the others. No game, no build: reads installer/port/jsp/*.cpp.
  python -I installer/tools/save_hook_chain_guard_test.py"""
import pathlib, re, sys
src = pathlib.Path(__file__).resolve().parent.parent / "port" / "jsp"
fails = []
users = {}
for p in sorted(src.glob("*.cpp")):
    t = p.read_text(encoding="utf-8", errors="replace")
    for m in re.finditer(r"ppu_register_function\(\s*(0x0014E898u?|kSaveUpdate)", t):
        fails.append(f"{p.name}: a plain ppu_register_function on 0x0014E898 (use jsp_hook_chain::install)")
    if re.search(r"jsp_hook_chain::install<[^>]+>\(\s*(0x0014E898u?|kSaveUpdate)", t): users[p.name] = True
for need in ("jsp_unlock.cpp", "feat_ghost_training.cpp", "jsp_roster.cpp"):
    if need not in users: fails.append(f"{need}: no jsp_hook_chain::install on the save update")
for f in fails: print("FAIL", f)
print(f"save_hook_chain_guard_test: {len(users)} chained wrappers ({', '.join(sorted(users))}), {len(fails)} failures")
sys.exit(1 if fails else 0)
