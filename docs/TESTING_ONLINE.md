# Testing Online Battle with rollback

A short guide for friends who test online play. Online play is experimental: things will break, and your reports are what fixes them.
Online fights are **2 vs 2** for now: each player has one fighter, the CPU fills the other slots.

## Before you start: one copy, same version

- **Keep one copy of the game.** If you had an older version, uninstall it first (Start menu > **Uninstall JSP Fan Revival**), or delete
  the old portable folder. Two copies side by side is the most common reason rollback does not start: the shortcut opens the old one.
- **Check the version.** The main menu shows it in the lower right corner, for example `J-Stars Victory VS-EX 0.7.0`. Both players must
  see exactly the same text there, and use the same gameplay mods (or none).

## Play online in 5 steps

1. **Download** `jsp-setup.exe` (or the portable zip) from the project's Releases page. Both players need the same download.
2. **Run setup.** It asks for your disc folder and your `EBOOT.elf` (see [What setup needs](#what-setup-needs)), then builds the game on
   your PC. This takes a while (minutes, longer on an older PC); let it finish. Online is off after setup. If Windows asks
   to allow the game through the firewall, click **Allow access**.
3. **Turn online on, then start the game.** The Start menu or desktop shortcut opens the settings window. Go to its **Online** tab.
   - A test build offers its online server there: click the button at the top, **Use** *server name* **(TEST BUILD)**. One click turns
     online on (with rollback). Nothing changes before you click, and settings you already have are kept. Setup's last page names it too.
   - Otherwise: choose re-psn, enter the server your group uses, then **Save online settings**.

   Then click **Start Game**. The first start installs the game data from your disc (a few minutes).
4. **Warm up (optional, not needed for smooth fights):** online fights prepare new graphics in the background, so a player whose game
   has not seen a character or effect yet no longer pauses both players. An effect may be missing for a moment the first time it
   appears. If you like, play one offline Free Battle first (Battle Modes > Free Battle > 1 Player, **2 vs 2**) with the characters you
   plan to use, then go straight to Online Battle.
5. Both players: **Main Menu > Battle Modes > Online Battle > Friendly Match**. One player picks **Create a Room** (the host), the
   other **Search for a Room** and joins it. When both are in the room, the host waits about 10 seconds, then starts the battle.
   Only the host picks characters; the other player is on Random Select.

After a match you both return to the room and the host can start the next fight. To leave, back out of the room with Circle.
**Esc** quits the game.

## How do I know rollback is on?

Look for these, in this order:

1. As the fight starts: `Rollback on: direct connection` (or `Rollback on: connected through the server`) at the bottom left, for a
   few seconds.
2. **During the whole fight: a ping counter in ms under the timer** (bottom right), for example `62 ms`. Green is below 100 ms,
   yellow below 180 ms, red above. It appears a second or two after the fight starts.

**No ms counter means no rollback**: that fight runs on the game's own netcode. See the first row of the table below.

## If something goes wrong

| What you see | What to do |
|---|---|
| **No ms counter during the fight** (no `Rollback on` line either). | 1. Check the main menu corner on both PCs: exactly the same version? If one PC still has an old copy, uninstall it and start the new one. 2. Go back to the Main Menu and read the dark band at the top (it stays 15 seconds): `Rollback is off: ...` names a setting to fix, `Rollback could not start: ...` says why. 3. Both leave the room and make a new one; the host waits about 10 seconds before starting. |
| **`The other player is on <version>; you're on <version>.`** | The two games are different versions, so rollback is off in this room. The player with the older version installs the same download as the other, then both make a new room. |
| **`Desync detected: match ended`** | The two games stopped agreeing on what happens, so rollback ended. From here on, each screen plays the fight on its own. Finish the fight, go back to the room and start the next one: it tries rollback again. Send both support bundles: a desync is the most useful report. |
| **The picture freezes.** | Wait up to a minute: the game recovers most freezes by itself within a few seconds. A match that stays frozen now ends on both PCs after about 60 seconds: the other player sees `Opponent disconnected` (or the reason), and on the frozen PC the match usually ends too, about 5 seconds later. If it stays frozen after that, close the game (Alt+F4, or Task Manager), then **make the support bundle before you start the game again** (it keeps the logs of the last two starts only). Say who froze, the host or the other player. |
| **`Reconnecting... N s`** during a fight. | The connection dropped for a moment. Wait a few seconds; after 5 seconds without data the match ends with `Opponent disconnected`. |
| **`Opponent disconnected`.** | The other player left or lost the connection. Make a new room when they are back. If the connection dropped just as a fighter went down, the match also ends this way, unless this PC had already confirmed the KO with both players' real inputs before the drop. |
| **`Communicating...` stays on screen** when you open Online Battle again after the other player quit mid-fight (`Connection has timed out.`, OK). | Fixed in this version: the next Online Battle goes through, with no need to restart the game. If it still stays for more than a minute, close the game and send both support bundles. |
| **The screen stays black after a match** (often after a rematch), then the game leaves the room about 30 seconds later. | Fixed in this version: the game now gets past that point by itself within about a second. If it still happens, wait for the game to return, then send both support bundles and say who had the black screen. |
| **Choppy or crackling sound** in an online fight. | Fight sound runs a little behind (about 1/20 of a second) to stay smooth; short gaps fade instead of cutting. It is worst when the game itself stalls. If it stays choppy, say when (first fight only, or all) and send the support bundle. |
| **The match ended when you pressed F9** (or a recording or push-to-talk key on F9). | Holding **F9** for 1.5 seconds ends a rollback match on purpose; a tap does nothing. Do not hold F9 during a fight: move push-to-talk (Discord and similar) and any other hold-down key off F9. A quick tap of a recording hotkey such as Alt+F9 is fine. |
| **`Connecting to opponent...` stays on screen.** | Wait: after 45 seconds the match ends with `Opponent did not reach the fight: match ended`. Make a new room. If it happens every time, send both support bundles. |
| **The room is not in the list.** | The host creates the room first; then the other player searches again. Check the version (main menu corner) and that the settings window's **Online** tab shows the same server on both PCs (in a test build, the **Use** *server name* **(TEST BUILD)** button at the top of the tab turns the build's own one on). |
| **The band says `the online name is taken`.** | Every player on the server needs a different online name. Change yours in the settings window's **Online** tab (3 to 16 letters, digits, `-` or `_`, starting with a letter). |
| **EU disc:** `Rollback is off: rollback needs the US disc (BLUS31519).` | Rollback needs the US disc. Online Battle still works, with the game's own netcode. |
| **Windows asks "Allow access?"** the first time you open Online Battle (the box can hide behind the game: press Alt+Tab if the game seems stuck). | Click **Allow access**. If you clicked Cancel, online still works, but more often through the server, which adds delay. Cancel can leave a rule that blocks the game, and setup keeps rules it did not make. To clear it: **Windows Security > Firewall & network protection > Allow an app through firewall > Change settings**, find the game's entry (**jsp** or **jsp.exe**, in the game folder), tick **Private** and **Public**, and click **OK**. |
| **"Windows protected your PC"** when you start `jsp-setup.exe`. | Click **More info**, then **Run anyway**. The files are not code-signed. To check the download, compare its hash with the `SHA256SUMS` file on the release page (PowerShell: `Get-FileHash .\jsp-setup.exe -A SHA256`). |
| **Your antivirus blocks or removes files.** | Restore the file from the quarantine, add the install folder as an exclusion (Windows Security > **Virus & threat protection** > **Manage settings** > **Add or remove exclusions**), then run **Build again** from the Start menu. |

## Support bundle (send this)

1. Close the game.
2. Start menu > **Make a support bundle (JSP Fan Revival)** (portable copy: double-click `support-bundle.cmd` in its folder).
3. It writes `jsp-support-<time>.zip` on your Desktop. It sends nothing by itself. Server addresses, online names and IP addresses are
   replaced by placeholders; open it and look before you send it.
4. Send the zip from **both** players, with a few lines:
   - who hosted and who joined, roughly where you are (same city, other country), wired or Wi-Fi;
   - what happened and when: did the ms counter show, did it feel like offline, any freeze, stutter, choppy sound, desync or crash;
   - the exact text of any message the game showed.

Make the bundle soon after the problem: it holds the logs of the last two game starts only. A match that ends on a desync or a
failure also writes a small report in `<install folder>\game\run\reports\`; the bundle includes the newest ten.

## What setup needs

- Your disc folder (the one with `PS3_GAME`), US or EU. Rollback needs the US disc.
- `EBOOT.elf`: the game's program file in decrypted form, made from your own copy of the game. The `EBOOT.BIN` on the disc is the
  encrypted form, and setup refuses it. This project does not explain how to make `EBOOT.elf`: see [RPCS3](https://rpcs3.net) and its
  documentation. If you already play the game in RPCS3, setup's "Use your RPCS3 install?" page can fill in both.

## Settings, if you want them

Online is off until you turn it on in the settings window's **Online** tab. A test build offers its server there: one click on
**Use** *server name* **(TEST BUILD)**. Otherwise: re-psn, a server, Save. Nothing changes before that. The server passes the match
through itself when the two PCs cannot connect directly (when its relay is on). The tab
suggests a random online name such as `Player1234`; rollback for Online Battle is on by default (US disc only). Online settings you already had are kept.

The settings window (Start menu or desktop shortcut), **Online** tab: the line at the top says what the next start does; it should start
with "Online Battle + rollback (2 vs 2)". You can change your online name there. Changes apply on the next start.
`JSP_ROLLBACK_PING=0` in `play_settings.txt` hides the ms counter.

## Known limits

- Experimental: expect bugs.
- Two players per room, one per PC, 2 vs 2, unless every PC sets `JSP_ROLLBACK_MAX_PLAYERS=3` or `4` (experimental: 3 or 4 players, one per PC; the after-match menu is off then). Friendly Match is the tested way. A Rank Match room is paired as before (it can get a rollback link by chance; not tested). The log names each room's kind (`[net] ranked: native room N: kind ...`). Rollback rules for Rank Match need `JSP_ROLLBACK_RANKED_DETECT=1` and `JSP_ROLLBACK_RANKED=1` on both PCs (experimental, not yet tried in a game). 3 vs 3 is offline only.
- If a player joins after the rollback link opened and the fight starts before the link is set up again, that fight shows "Rollback off for this fight" and uses the game's own connection; the link is set up again for the new count after the fight.
- Only the host picks characters.
- A sudden gap in the connection itself (a tenth of a second or more with no data) can still cause a short hitch.
- Gameplay mods turn the game's own online off for the session.
- A public test server may be down or restarted, and your online name is not reserved. Each game also opens a hidden connection named `<your online name>-rb`, which may show up in the server's logs.
- Matches through the server (`connected through the server`) have more delay than direct ones.

### Ranked Match check (test14, two PCs, the same build)

1. Friendly host and joiner, with Create a Room and Search for a Room. Both PCs log `[net] ranked: room kind detection log only` and
   `[net] ranked: native room N: kind friendly`, never `kind ranked`. Play one match, then Fight again, then Select character: the
   ownership line says OK, and there is no `[sceNpScore] RecordScore(...) HELD` line.
2. On the joiner, start a Rank Match search, cancel it, and join a Friendly room within about 5 s. The room must still be `kind friendly`,
   and the rollback link must open.
3. With `JSP_NATIVE_TRACE=1`, go through the Friendly create / search and the Rank Match menus. The scene targets 2A95B8 / 2A8B70 must
   show up only in Rank Match (the room lines list the targets seen in each room); note whether 292090 ever runs next to them.
4. Rank Match with the defaults. Both PCs log the room's kind; the fight plays as in test13, and `[sceNpScore] RecordScore(...)` appears
   without HELD.
5. Optional, `JSP_ROLLBACK_RANKED_DETECT=1` and `JSP_ROLLBACK_RANKED=1` on both PCs: if the host logs `ranked: host decision: cancel`, no
   PC may log `native fight taken over` for that match; otherwise both log it at the first save, and any RecordScore comes after
   `score uploads allowed again`.

### Online 1 vs 1 check (test14, two copies or two PCs, the same build)

Host: `JSP_ONLINE_MODE=1v1`, `JSP_1V1_TRACE=1`, `JSP_NATIVE_TRACE=1`. Joiner: the defaults. Evidence and design: `D:\jsp-audit\test14\ONE-VS-ONE.md`.

1. Friendly room, one match. Both PCs log the offer and the first answer (`[net] 1v1: first offer` / `first answer`). The builder lines
   `[online] 1v1 room write` and `1v1 world write (ok)` are identical on both PCs, and the before / after world dumps are byte-equal.
   Then `[net] 1v1 check, match 0: built 1 vs 1 here, 1 vs 1 there: ok`, the ownership line is ok, the fight has 2 fighters, 0 tick
   hashes differ, and "Match over" comes on a KO and on a time-up.
2. Rematch with `JSP_ROLLBACK_PICK=1` and native select: Fight again, then Select character. The world write comes again each time, the
   pick line says `versus`, and after each fight `[online] 1v1: the room's own teams back` appears in the room.
3. Off switch: the joiner sets `JSP_ONLINE_1V1=0`. Both PCs log 2 vs 2, and the fight has 4 fighters.
4. Race probes:
   - The host presses Cross the moment the joiner enters the room. The Cross is held (`the start ... waits`, with the on-screen line
     "1 vs 1: waiting for the other player to confirm...") until the answer arrives.
   - Close the joiner's link (Online page Off) 1 s before the host's Cross.
   - Close only the host's link, wait 13 s, then press Cross.
   - Both logs must show the same mode for every fight, or `[net] 1v1 check ... REFUSED` on at least one PC. Record the Cross-to-builder
     time on each PC; the hold (kHoldMs) is 5 s.
5. Defaults (`JSP_ONLINE_MODE` unset): 2 vs 2 with 4 fighters, no `waits` lines, and Leave room with Circle then Cross works.
6. The start gate's assumptions (review 2; record each answer in ONE-VS-ONE.md):
   - Does "Go to battle" open a confirm box? If yes, which Cross starts the fight: the one on the main page or the one in the box?
   - Is the start Cross pressed while the room's main page 0x00290FF4 runs (`JSP_NATIVE_TRACE=1`: its update in the last 500 ms)? Does
     0x00290FF4 keep running under the Leave-room box (if not, the 10 s Circle exemption can go)?
   - On each PC, the time from the host's Cross to that PC's last room frame (0x00292090) before the loading. The joiner's must stay well
     under 2.4 s (5 s hold - 2 s fresh ack - 0.5 s late ack - trips).
7. Quick rematch: with `JSP_ROLLBACK_PICK=1`, press READY at once after a 1 vs 1 match, 5 times. No `1v1 check ... REFUSED`; a
   `the last build is match N's ... reported again` line is fine.
8. Traffic at the defaults: with `JSP_ONLINE_MODE` unset, the 'O' messages stop after the first answer, and none are sent during a fight.
