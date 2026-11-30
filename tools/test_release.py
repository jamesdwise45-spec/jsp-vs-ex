#!/usr/bin/env python3
"""Tests for tools/release.py on small fixture repositories (no network, no game files).

    python3 tools/test_release.py
"""
import contextlib
import io
import pathlib
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import release  # noqa: E402

CMAKE = "cmake_minimum_required(VERSION 3.20)\nproject({name}\n    VERSION {v}\n    LANGUAGES C CXX\n)\n"
LOG = """# Changelog

## [Unreleased]

### For players

- Added a thing.

### Added

- Technical detail of the thing.

## [0.1.0] - 2026-01-02

- First.
"""
TMP = None
CASES = 0


def repo(version="0.1.0", cmake=None, log=LOG):
    d = pathlib.Path(tempfile.mkdtemp(dir=TMP))
    (d / "installer/port/jsp").mkdir(parents=True)
    (d / release.VERSION_FILE).write_text(version + "\n", encoding="utf-8")
    for rel, name in zip(release.CMAKE_FILES, ("jsp", "JStarsRecomp")):
        v = cmake.get(rel, version) if cmake else version
        (d / rel).write_text(CMAKE.format(name=name, v=v), encoding="utf-8")
    if log is not None:
        (d / release.CHANGELOG).write_text(log, encoding="utf-8")
    return d


def snapshot(d):
    return {p.relative_to(d).as_posix(): p.read_text(encoding="utf-8") for p in d.rglob("*") if p.is_file()}


def run(*args):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = release.main(list(args))
    return code, out.getvalue()


def expect(cond, what):
    global CASES
    CASES += 1
    if not cond:
        print(f"FAIL: {what}")
        sys.exit(1)


def main():
    global TMP
    with tempfile.TemporaryDirectory() as t:
        TMP = t
        # check
        d = repo()
        code, out = run("--root", str(d), "--check")
        expect(code == 0 and out.strip() == "release: OK (0.1.0)", "check ok")
        code, out = run("--root", str(d))
        expect(code == 0, "check is the default")
        d = repo("0.0.1", log="# Changelog\n\n## [Unreleased]\n\n- x\n")
        expect(run("--root", str(d), "--check")[0] == 0, "0.0.1 needs no own section")
        d = repo(cmake={release.CMAKE_FILES[0]: "0.1.1"})
        code, out = run("--root", str(d), "--check")
        expect(code == 1 and release.CMAKE_FILES[0] in out and out.count("\n") == 1, "cmake mismatch, one line")
        d = repo("1.2")
        expect("not a plain X.Y.Z" in run("--root", str(d), "--check")[1], "version not plain")
        # a test build: X.Y.Z-testN in installer/VERSION only, the rest names X.Y.Z
        d = repo()
        (d / release.VERSION_FILE).write_text("0.1.0-test16\n", encoding="utf-8")
        code, out = run("--root", str(d), "--check")
        expect(code == 0 and out.strip() == "release: OK (0.1.0-test16)", "test build accepted")
        for bad in ("0.1.0-test0", "0.1.0-beta1", "0.1.0-test", "0.1-test3"):
            d = repo()
            (d / release.VERSION_FILE).write_text(bad + "\n", encoding="utf-8")
            expect(run("--root", str(d), "--check")[0] == 1, "refused: " + bad)
        d = repo(cmake={release.CMAKE_FILES[0]: "0.1.1"})
        (d / release.VERSION_FILE).write_text("0.1.0-test16\n", encoding="utf-8")
        code, out = run("--root", str(d), "--check")
        expect(code == 1 and "0.1.1" in out, "test build: CMake must name the release")
        d = repo("0.2.0")
        (d / release.VERSION_FILE).write_text("0.2.0-test1\n", encoding="utf-8")
        expect("no '## [0.2.0]'" in run("--root", str(d), "--check")[1], "test build: CHANGELOG needs its release")
        d = repo("0.2.0")
        expect("no '## [0.2.0]'" in run("--root", str(d), "--check")[1], "changelog lacks current version")
        d = repo(log="# Changelog\n\n## [0.1.0] - 2026-01-02\n\n- First.\n")
        expect("Unreleased" in run("--root", str(d), "--check")[1], "no Unreleased first")
        d = repo(log=None)
        expect("CHANGELOG.md: missing" in run("--root", str(d), "--check")[1], "no changelog")
        d = repo()
        (d / release.CMAKE_FILES[0]).write_text("project(x)\n", encoding="utf-8")
        expect("no project(" in run("--root", str(d), "--check")[1], "cmake without version")

        # bump
        d = repo()
        code, out = run("--root", str(d), "bump", "0.2.0")
        expect(code == 0 and "installer/VERSION" in out and "Next:" in out, "bump exact")
        expect(snapshot(d)[release.VERSION_FILE] == "0.2.0\n", "VERSION written")
        for rel in release.CMAKE_FILES:
            expect(release.cmake_version(snapshot(d)[rel]) == "0.2.0", "cmake written " + rel)
            expect("cmake_minimum_required(VERSION 3.20)" in snapshot(d)[rel], "minimum untouched")
        log = snapshot(d)[release.CHANGELOG]
        expect(log.startswith("# Changelog\n\n## [Unreleased]\n\n## [0.2.0] - 20"), "changelog heading turned")
        expect("- Added a thing." in release.find_section(log, "0.2.0"), "entries moved under the version")
        expect(run("--root", str(d), "--check")[0] == 0, "check ok after bump")
        expect(run("--root", str(d), "bump", "patch")[0] == 1, "second bump: Unreleased empty")
        for arg, want in (("major", "1.0.0"), ("minor", "0.2.0"), ("patch", "0.1.1")):
            d = repo()
            expect(run("--root", str(d), "bump", arg)[0] == 0 and snapshot(d)[release.VERSION_FILE] == want + "\n",
                   f"bump {arg} -> {want}")

        # refusals leave the tree unchanged
        def refused(d, arg, text):
            before = snapshot(d)
            code, out = run("--root", str(d), "bump", arg)
            expect(code == 1 and text in out and snapshot(d) == before, f"refuse {arg}: {text}")

        refused(repo(), "0.1.0", "not greater")
        refused(repo(), "0.0.9", "not greater")
        refused(repo(), "1.0", "is not X.Y.Z")
        refused(repo(log="# Changelog\n\n## [Unreleased]\n\n## [0.1.0] - 2026-01-02\n\n- First.\n"), "patch", "empty")
        refused(repo(cmake={release.CMAKE_FILES[0]: "9.9.9"}), "patch", release.CMAKE_FILES[0])

        # notes
        d = repo()
        code, out = run("--root", str(d), "notes", "0.1.0")
        expect(code == 0 and out.strip() == "- First.", "notes body only")
        code, out = run("--root", str(d), "notes", "0.1.0")
        expect("Unreleased" not in out, "notes stop at the next heading")
        expect(run("--root", str(d), "notes", "9.9.9")[0] == 1, "notes for a missing version")
        # notes: the player part and a link; a version without a player part prints its whole section
        log2 = ("# Changelog\n\n## [Unreleased]\n\n## [0.2.0] - 2026-02-01\n\n### For players\n\n- Plain line.\n\n"
                "### Added\n\n- Technical line.\n\n## [0.1.0] - 2026-01-02\n\n- First.\n")
        d = repo("0.2.0", log=log2)
        code, out = run("--root", str(d), "notes", "0.2.0")
        expect(code == 0 and out.startswith("- Plain line.") and "Technical line" not in out, "notes: the player part only")
        expect("blob/v0.2.0/CHANGELOG.md" in out, "notes: link to the full changelog of that tag")
        expect("For players" not in out, "notes: no heading inside the notes")
        log3 = log2.replace("- Plain line.", "**New**\n\n- Plain line.\n\n**Fixed**\n\n- A fix.")
        d = repo("0.2.0", log=log3)
        out = run("--root", str(d), "notes", "0.2.0")[1]
        expect(out.startswith("**New**") and "**Fixed**\n\n- A fix." in out and "Technical line" not in out,
               "notes: bold New/Fixed labels stay inside the player part")
        expect(run("--root", str(d), "notes", "0.1.0")[1].strip() == "- First.", "notes: old section without a player part")
        d = repo("0.2.0", log=log2.replace("- Plain line.", ""))
        expect("Technical line" in run("--root", str(d), "notes", "0.2.0")[1], "notes: an empty player part falls back")
        # bump needs the player part
        refused(repo(log="# Changelog\n\n## [Unreleased]\n\n### Added\n\n- Tech only.\n\n## [0.1.0] - 2026-01-02\n\n- First.\n"),
                "patch", "For players")
        refused(repo(log="# Changelog\n\n## [Unreleased]\n\n### For players\n\n### Added\n\n- Tech.\n\n"
                         "## [0.1.0] - 2026-01-02\n\n- First.\n"), "patch", "For players")
        d = repo()
        code, out = run("--root", str(d), "bump", "0.2.0")
        notes = run("--root", str(d), "notes", "0.2.0")[1]
        expect(code == 0 and notes.startswith("- Added a thing.") and "Technical detail" not in notes,
               "bump keeps the player part, notes show only it")

        # version spans in the docs
        readme = ("Get the <!-- version -->[0.1.0 pre-release](https://x/releases/tag/v0.1.0)<!-- /version --> or "
                  "<!-- version -->`jsp-0.1.0-portable.zip`<!-- /version -->.\nSince 0.1.0, testers played it.\n")
        d = repo()
        (d / "README.md").write_text(readme, encoding="utf-8")
        (d / "docs").mkdir()
        (d / "docs/A.md").write_text("Status <!-- version -->0.1.0<!-- /version -->.\n", encoding="utf-8")
        expect(run("--root", str(d), "--check")[0] == 0, "spans equal to VERSION pass")
        code, out = run("--root", str(d), "bump", "0.2.0")
        expect(code == 0 and "README.md" in out and "docs/A.md" in out, "bump lists the docs it rewrote")
        got = snapshot(d)
        expect("[0.2.0 pre-release](https://x/releases/tag/v0.2.0)" in got["README.md"], "link span rewritten, tag too")
        expect("`jsp-0.2.0-portable.zip`" in got["README.md"], "file name span rewritten")
        expect("Since 0.1.0, testers" in got["README.md"], "text outside the spans left alone")
        expect("<!-- version -->0.2.0<!-- /version -->" in got["docs/A.md"], "span in docs/ rewritten")
        expect("## [0.1.0] - 2026-01-02" in got[release.CHANGELOG], "CHANGELOG history untouched")
        expect(run("--root", str(d), "--check")[0] == 0, "check passes after bump")
        d = repo()
        (d / "README.md").write_text(readme.replace("v0.1.0)", "v0.0.9)"), encoding="utf-8")
        code, out = run("--root", str(d), "--check")
        expect(code == 1 and "README.md:1: version span says 0.0.9" in out, "stale span inside a link fails the check")
        d = repo()
        (d / "README.md").write_text("Old <!-- version -->0.0.9<!-- /version -->.\n", encoding="utf-8")
        refused(d, "patch", "README.md:1")
        d = repo()
        (d / "README.md").write_text("A <!-- version -->0.1.0\n<!-- /version -->\n", encoding="utf-8")
        expect("open and close on one line" in run("--root", str(d), "--check")[1], "a span over two lines fails")
        d = repo()
        (d / "README.md").write_text("A <!-- version -->latest<!-- /version -->\n", encoding="utf-8")
        expect("holds no X.Y.Z" in run("--root", str(d), "--check")[1], "a span without a version fails")
        # .recomp.json: x-version follows VERSION; status turns "released" from 1.0.0 on
        rj = '{\n  "game": "G",\n  "status": "in-progress",\n  "x-version": "0.1.0",\n  "notes": "n"\n}\n'
        d = repo()
        (d / release.RECOMP_JSON).write_text(rj, encoding="utf-8")
        expect(run("--root", str(d), "--check")[0] == 0, ".recomp.json x-version equal to VERSION passes")
        code, out = run("--root", str(d), "bump", "minor")
        got = snapshot(d)[release.RECOMP_JSON]
        expect(code == 0 and release.RECOMP_JSON in out, "bump lists .recomp.json")
        expect('"x-version": "0.2.0"' in got and '"status": "in-progress"' in got, "0.x bump rewrites x-version, keeps status")
        expect(got.replace("0.2.0", "0.1.0") == rj, "nothing else in .recomp.json changes")
        code, out = run("--root", str(d), "bump", "1.0.0")
        expect(code == 1, "bump refused: the Unreleased section is empty after the first bump")
        d = repo()
        (d / release.RECOMP_JSON).write_text(rj, encoding="utf-8")
        code, out = run("--root", str(d), "bump", "major")
        got = snapshot(d)[release.RECOMP_JSON]
        expect(code == 0 and '"x-version": "1.0.0"' in got and '"status": "released"' in got, "1.0.0 sets status released")
        d = repo()
        (d / release.RECOMP_JSON).write_text(rj.replace("in-progress", "paused"), encoding="utf-8")
        run("--root", str(d), "bump", "major")
        expect('"status": "paused"' in snapshot(d)[release.RECOMP_JSON], "a paused status is left alone")
        d = repo()
        (d / release.RECOMP_JSON).write_text(rj.replace('"x-version": "0.1.0"', '"x-version": "0.0.9"'), encoding="utf-8")
        code, out = run("--root", str(d), "--check")
        expect(code == 1 and "x-version is 0.0.9" in out, "stale x-version fails the check")
        refused(d, "patch", "x-version is 0.0.9")
        # CITATION.cff: version follows VERSION, date-released is the bump date
        cff = 'cff-version: 1.2.0\ntitle: "T"\nversion: 0.1.0\ndate-released: 2026-01-01\n'
        d = repo()
        (d / release.CITATION).write_text(cff, encoding="utf-8")
        expect(run("--root", str(d), "--check")[0] == 0, "CITATION.cff version equal to VERSION passes")
        code, out = run("--root", str(d), "bump", "minor")
        got = snapshot(d)[release.CITATION]
        expect(code == 0 and release.CITATION in out, "bump lists CITATION.cff")
        expect("\nversion: 0.2.0\n" in got and "date-released: 2026-01-01" not in got and "date-released: 20" in got,
               "bump rewrites version and date-released")
        expect(got.startswith('cff-version: 1.2.0\ntitle: "T"\nversion: 0.2.0\n'), "nothing else in CITATION.cff changes")
        d = repo()
        (d / release.CITATION).write_text(cff.replace("version: 0.1.0", "version: 0.0.9"), encoding="utf-8")
        expect("CITATION.cff: version is 0.0.9" in run("--root", str(d), "--check")[1], "stale CITATION.cff version fails")
        (d / release.CITATION).write_text(cff.replace("\nversion: 0.1.0", ""), encoding="utf-8")
        expect("no 'version:' line" in run("--root", str(d), "--check")[1], "CITATION.cff without version fails")
        d = repo()
        (d / release.RECOMP_JSON).write_text(rj.replace('  "x-version": "0.1.0",\n', ""), encoding="utf-8")
        expect('no "x-version" field' in run("--root", str(d), "--check")[1], "missing x-version fails the check")
    print(f"test_release: ok ({CASES} cases)")


if __name__ == "__main__":
    main()
