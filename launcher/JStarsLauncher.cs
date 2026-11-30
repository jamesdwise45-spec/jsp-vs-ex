// J-Stars Victory VS+ launcher: a small window that replaces "Play J-Stars.bat"
// and "J-Stars Settings.bat". Built with the C# compiler that ships with Windows
// (see build_launcher.bat), so nothing needs installing. C# 5 only: that compiler
// knows no string interpolation, ?. or nameof.
//
// What it does when you press Start Game (same steps as jstars\play.ps1):
//   save the settings to jstars\play_settings.txt, mount the ISO read-only,
//   turn CPU boost on, start the game with the same environment as play.ps1,
//   hide the launcher once the game's window is up, wait until the game closes,
//   turn boost off (if ticked), unmount, and end the launcher. If the game never
//   opened a window, the launcher comes back instead and shows what happened.
// Exit (or closing the launcher) while the game runs closes the game window the
// normal way (WM_CLOSE, like clicking its X) and only offers a forced stop if the
// game has not closed after 20 seconds.
// Log of each start: jstars\run\launcher_log.txt (overwritten each time).

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace JStarsLauncher
{
    // ---- RefreshMatch: the screen's refresh rate and the game's 30 fps (toolkit patch 8051). The same rule and note as firstrun.py
    // (refresh_even, refresh_note); refresh_match_test.py checks both launchers carry this block unchanged and that C# and Python agree.
    // A rate is even for 30 fps when it is a multiple of 30 or one below one (59 = 59.94 Hz): 60, 120, 240 show every frame for the
    // same number of refreshes; 144 shows them for 4, 5, 5, 5, 5. "Fullscreen (smoothest)" writes FULLSCREEN=1 and REFRESH_MATCH=auto:
    // the game then switches the screen to 120 Hz (or 60 / 240) while it is fullscreen and in front, and puts the player's rate back.
    static class RefreshMatch
    {
        public const string Key = "REFRESH_MATCH";

        public static bool Even(int hz) { return hz >= 30 && (hz % 30 == 0 || (hz + 1) % 30 == 0); }

        // The note for a screen at hz, or null when there is nothing to say (even, or the rate is not known: 0 / 1 = hardware default).
        public static string Note(int hz)
        {
            if (hz <= 1 || Even(hz)) return null;
            return "Your screen runs at " + hz + " Hz. For smoother motion, use " + (hz >= 100 ? "120 Hz or 240 Hz" : "60 Hz") + ", or Fullscreen.";
        }

        // The primary screen's current refresh rate (EnumDisplaySettings, ENUM_CURRENT_SETTINGS); 0 = not known.
        public static int CurrentHz()
        {
            try
            {
                var dm = new byte[220];                       // DEVMODEW
                dm[68] = 220; dm[69] = 0;                     // dmSize
                if (!EnumDisplaySettingsW(null, -1, dm)) return 0;
                return BitConverter.ToInt32(dm, 184);         // dmDisplayFrequency
            }
            catch (Exception) { return 0; }
        }

        // True when the settings lines already ask for it (REFRESH_MATCH=auto or 1).
        public static bool On(List<string> other)
        {
            foreach (string l in other)
            {
                int eq = l.IndexOf('=');
                if (eq > 0 && l.Substring(0, eq).Trim() == Key)
                {
                    string v = l.Substring(eq + 1).Trim();
                    return v.Equals("auto", StringComparison.OrdinalIgnoreCase) || v == "1";
                }
            }
            return false;
        }

        // The one-click "Fullscreen (smoothest)": REFRESH_MATCH=auto, once, in the lines the window writes back (FULLSCREEN is the
        // window's own radio button).
        public static void UseSmoothest(List<string> other)
        {
            other.RemoveAll(delegate (string l) { int eq = l.IndexOf('='); return eq > 0 && l.Substring(0, eq).Trim() == Key; });
            other.Add(Key + "=auto");
        }

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern bool EnumDisplaySettingsW(string device, int mode, [In, Out] byte[] dm);
    }
    // ---- end RefreshMatch

    static class Program
    {
        [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

        [STAThread]
        // "J-Stars Launcher.exe --screenshots <folder>" saves a picture of every page
        // and closes again, without saving settings (for checking the layout).
        static void Main(string[] args)
        {
            try { SetProcessDPIAware(); } catch { }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var f = new LauncherForm();
            if (args.Length == 2 && args[0] == "--screenshots") f.ShotDir = args[1];
            Application.Run(f);
        }
    }

    // One remappable pad input on the Keyboard or Keyboard & Mouse page. The game
    // reads the active page's keys as PAD_KEY_<Id>.
    class PadAction
    {
        public string Id, Label; public int DefaultVk, Vk; public Button Box; public List<PadAction> Set;
        public PadAction(string id, string label, Keys def) { Id = id; Label = label; DefaultVk = (int)def; Vk = DefaultVk; }
    }

    // One PS3 button on the Controller page: the Xbox-style button that presses it (PAD_BTN_<Id>).
    class PadButton
    {
        public string Id, Label, Default, Value; public ComboBox Box;
        public PadButton(string id, string label, string def) { Id = id; Label = label; Default = def; Value = def; }
    }

    // The two online settings files shared by the ports, in the shared folder (see SharedDir): repsn.ini ([repsn]
    // enabled, server, name) and community.ini ([community] enabled, active; [preset LABEL] address, name). The
    // launcher only writes the keys it owns and keeps every other line (comments, unknown keys) as it was.
    // Files are untrusted input: at most 64 KB, lines of at most 512 bytes; a file outside that is not read and not
    // overwritten. Saves go to a temp file in the same folder, flushed to disk, then replace the old file in one step.
    class OnlineIni
    {
        public const int MaxFileBytes = 64 * 1024, MaxLineBytes = 512, MaxPresets = 64;

        class Sec { public string Name; public List<string> Lines = new List<string>(); }   // Name == null: lines before the first header
        readonly List<Sec> secs = new List<Sec>();
        public readonly string FilePath;
        public bool Exists;

        public OnlineIni(string path) { FilePath = path; secs.Add(new Sec()); }

        // Returns null when read, else why the file cannot be used.
        public static string Load(string path, out OnlineIni ini)
        {
            ini = new OnlineIni(path);
            if (!File.Exists(path)) return null;
            string fn = Path.GetFileName(path);
            if (new FileInfo(path).Length > MaxFileBytes) return fn + " is larger than 64 KB; not read.";
            string text;
            try { text = File.ReadAllText(path, Encoding.UTF8); }
            catch (Exception e) { return "Cannot read " + fn + ": " + e.Message; }
            ini.Exists = true;
            Sec cur = ini.secs[0];
            foreach (string raw in text.Split('\n'))
            {
                string line = raw.TrimEnd('\r');
                if (Encoding.UTF8.GetByteCount(line) > MaxLineBytes) return fn + " has a line longer than 512 bytes; not read.";
                string t = line.Trim();
                if (t.Length > 2 && t[0] == '[' && t[t.Length - 1] == ']')
                {
                    cur = new Sec { Name = t.Substring(1, t.Length - 2).Trim() };
                    ini.secs.Add(cur);
                }
                cur.Lines.Add(line);
            }
            // a trailing newline made one empty last line: drop it so a rewrite does not grow the file
            Sec last = ini.secs[ini.secs.Count - 1];
            if (last.Lines.Count > 0 && last.Lines[last.Lines.Count - 1].Length == 0) last.Lines.RemoveAt(last.Lines.Count - 1);
            return null;
        }

        Sec Find(string name)
        {
            foreach (Sec s in secs)
                if (s.Name != null && string.Equals(s.Name, name, StringComparison.OrdinalIgnoreCase)) return s;
            return null;
        }

        static bool KeyLine(string line, string key)
        {
            string t = line.Trim();
            if (t.Length == 0 || t[0] == ';' || t[0] == '#' || t[0] == '[') return false;
            int eq = t.IndexOf('=');
            return eq > 0 && string.Equals(t.Substring(0, eq).Trim(), key, StringComparison.OrdinalIgnoreCase);
        }

        public string Get(string section, string key)
        {
            Sec s = Find(section);
            if (s == null) return null;
            string v = null;
            foreach (string l in s.Lines)
                if (KeyLine(l, key)) v = l.Substring(l.IndexOf('=') + 1).Trim();   // the last one wins
            return v;
        }

        public void Set(string section, string key, string value)
        {
            Sec s = Find(section);
            if (s == null) { s = new Sec { Name = section }; s.Lines.Add("[" + section + "]"); secs.Add(s); }
            for (int i = s.Lines.Count - 1; i >= 0; i--)   // the last one wins, so that is the one to change
                if (KeyLine(s.Lines[i], key)) { s.Lines[i] = key + "=" + value; return; }
            int at = s.Lines.Count;
            while (at > 1 && s.Lines[at - 1].Trim().Length == 0) at--;   // before the blank lines that end the section
            s.Lines.Insert(at, key + "=" + value);
        }

        // A comment at the top of a file that does not exist yet.
        public void SetPreamble(string comment)
        {
            if (!Exists && secs[0].Lines.Count == 0) secs[0].Lines.Add(comment);
        }

        public List<string> PresetLabels()
        {
            var r = new List<string>();
            foreach (Sec s in secs)
                if (s.Name != null && s.Name.StartsWith("preset ", StringComparison.OrdinalIgnoreCase)) r.Add(s.Name.Substring(7).Trim());
            return r;
        }

        public void RemovePreset(string label)
        {
            for (int i = secs.Count - 1; i > 0; i--)
                if (secs[i].Name != null && string.Equals(secs[i].Name, PresetSection(label), StringComparison.OrdinalIgnoreCase)) secs.RemoveAt(i);
        }

        public static string PresetSection(string label) { return "preset " + label; }

        string Render()
        {
            var sb = new StringBuilder();
            foreach (Sec s in secs) foreach (string l in s.Lines) sb.Append(l).Append("\r\n");
            return sb.ToString();
        }

        // Temp file beside the target, flushed to disk, then File.Replace (or a move for a new file). On any failure
        // the temp file is removed and the old file stays as it was. Returns null or an error text.
        public string Save()
        {
            string fn = Path.GetFileName(FilePath);
            string text = Render();
            if (Encoding.UTF8.GetByteCount(text) > MaxFileBytes) return fn + " would be larger than 64 KB; not saved.";
            string tmp = FilePath + ".tmp" + Process.GetCurrentProcess().Id;
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(FilePath));
                byte[] data = new UTF8Encoding(false).GetBytes(text);
                using (var fs = new FileStream(tmp, FileMode.Create, FileAccess.Write, FileShare.None, 4096, FileOptions.WriteThrough))
                {
                    fs.Write(data, 0, data.Length);
                    fs.Flush(true);
                }
                if (File.Exists(FilePath)) File.Replace(tmp, FilePath, null);
                else File.Move(tmp, FilePath);
                Exists = true;
                return null;
            }
            catch (Exception e)
            {
                try { if (File.Exists(tmp)) File.Delete(tmp); } catch { }
                return "Cannot save " + fn + ": " + e.Message;
            }
        }

        // The shared folder: PS3RECOMP_SHARED_DIR, else <install root>\shared when jsp-install.ini says portable=1,
        // else %APPDATA%\PS3Recomp.
        public static string SharedDir(string installRoot)
        {
            string env = Environment.GetEnvironmentVariable("PS3RECOMP_SHARED_DIR");
            if (!string.IsNullOrEmpty(env)) return env;
            try
            {
                string ini = Path.Combine(installRoot, "jsp-install.ini");   // same rule as the settings window
                if (File.Exists(ini))
                    foreach (string line in File.ReadAllLines(ini))
                        if (line.Replace(" ", "").ToLowerInvariant() == "portable=1") return Path.Combine(installRoot, "shared");
            }
            catch { }
            return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "PS3Recomp");
        }

        static bool Alnum(char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'); }

        // host[:port]: letters, digits, '.', '-' or '_' in the host, a port of 1..65535 when given.
        public static bool ValidAddress(string a)
        {
            if (a == null || a.Length == 0 || a.Length > 260) return false;
            string host = a;
            int c = a.LastIndexOf(':');
            if (c >= 0)
            {
                host = a.Substring(0, c);
                string ps = a.Substring(c + 1);
                int port;
                if (ps.Length == 0 || ps.Length > 5) return false;
                foreach (char ch in ps) if (ch < '0' || ch > '9') return false;
                if (!int.TryParse(ps, out port) || port < 1 || port > 65535) return false;
            }
            if (host.Length == 0 || host.Length > 253) return false;
            foreach (char ch in host)
                if (!(Alnum(ch) || ch == '.' || ch == '-' || ch == '_')) return false;
            return true;
        }

        // Online name: 3 to 16 of A-Z a-z 0-9 _ -, starting with a letter.
        public static bool ValidName(string n)
        {
            if (n == null || n.Length < 3 || n.Length > 16) return false;
            if (!Alnum(n[0]) || (n[0] >= '0' && n[0] <= '9')) return false;
            foreach (char ch in n) if (!(Alnum(ch) || ch == '_' || ch == '-')) return false;
            return true;
        }

        // Preset label: 1 to 32 of A-Z a-z 0-9 _ -.
        public static bool ValidLabel(string n)
        {
            if (n == null || n.Length < 1 || n.Length > 32) return false;
            foreach (char ch in n) if (!(Alnum(ch) || ch == '_' || ch == '-')) return false;
            return true;
        }
    }

    // LAN discovery for re-psn (the DISCOVER request and reply of re-psn's server/discover.go and client/psnr.c, as of its
    // main branch after the LAN discovery merges). The request is 64 bytes: "PSNR", type 0x04, a 4-byte nonce, zeros.
    // The reply is exactly 52 bytes: "PSNR", type 0x84, the nonce, tcp_port u16, udp_port u16, flags u8 (bit 0: relay),
    // players u16, name[24], version[12], all big-endian, text NUL-padded. Replies are untrusted input: anything of
    // the wrong length, magic, type or nonce, or with port 0, is ignored; text is cut at the first NUL and every
    // byte outside printable ASCII becomes '?'. Only servers started with -discover answer, and only on the same
    // subnet; the reply goes to the sender of the request.
    class LanServer { public string Ip, Name, Version; public int TcpPort, UdpPort, Players; public bool Relay; }

    static class LanDiscover
    {
        public const int DefaultPort = 36100, RequestLen = 64, ReplyLen = 52, MaxFound = 16;

        public static byte[] BuildRequest(uint nonce)
        {
            byte[] r = new byte[RequestLen];
            r[0] = (byte)'P'; r[1] = (byte)'S'; r[2] = (byte)'N'; r[3] = (byte)'R';
            r[4] = 0x04;
            r[5] = (byte)(nonce >> 24); r[6] = (byte)(nonce >> 16); r[7] = (byte)(nonce >> 8); r[8] = (byte)nonce;
            return r;
        }

        static string Text(byte[] b, int off, int n)
        {
            var sb = new StringBuilder();
            for (int i = 0; i < n && b[off + i] != 0; i++)
                sb.Append(b[off + i] >= 0x20 && b[off + i] < 0x7f ? (char)b[off + i] : '?');
            return sb.ToString();
        }

        // Returns null for anything that is not a well-formed reply to this nonce.
        public static LanServer ParseReply(byte[] b, int len, uint nonce, string fromIp)
        {
            if (b == null || len != ReplyLen || b.Length < ReplyLen || fromIp == null) return null;
            if (b[0] != 'P' || b[1] != 'S' || b[2] != 'N' || b[3] != 'R' || b[4] != 0x84) return null;
            uint n = ((uint)b[5] << 24) | ((uint)b[6] << 16) | ((uint)b[7] << 8) | b[8];
            if (n != nonce) return null;
            var s = new LanServer();
            s.Ip = fromIp;
            s.TcpPort = (b[9] << 8) | b[10];
            s.UdpPort = (b[11] << 8) | b[12];
            s.Relay = (b[13] & 1) != 0;
            s.Players = (b[14] << 8) | b[15];
            s.Name = Text(b, 16, 24);
            s.Version = Text(b, 40, 12);
            if (s.TcpPort == 0) return null;
            return s;
        }

        // 255.255.255.255 plus the directed broadcast address of each IPv4 interface that is up.
        public static List<System.Net.IPAddress> Destinations()
        {
            var list = new List<System.Net.IPAddress> { System.Net.IPAddress.Broadcast };
            try
            {
                foreach (var nic in System.Net.NetworkInformation.NetworkInterface.GetAllNetworkInterfaces())
                {
                    if (nic.OperationalStatus != System.Net.NetworkInformation.OperationalStatus.Up) continue;
                    if (nic.NetworkInterfaceType == System.Net.NetworkInformation.NetworkInterfaceType.Loopback) continue;
                    foreach (var ua in nic.GetIPProperties().UnicastAddresses)
                    {
                        if (ua.Address.AddressFamily != System.Net.Sockets.AddressFamily.InterNetwork || ua.IPv4Mask == null) continue;
                        byte[] a = ua.Address.GetAddressBytes(), m = ua.IPv4Mask.GetAddressBytes();
                        if (a.Length != 4 || m.Length != 4) continue;
                        byte[] d = new byte[4];
                        for (int i = 0; i < 4; i++) d[i] = (byte)(a[i] | ~m[i]);
                        var ip = new System.Net.IPAddress(d);
                        if (!list.Contains(ip) && list.Count < 32) list.Add(ip);
                    }
                }
            }
            catch { }
            return list;
        }

        // Blocks for about timeoutMs; run it on a worker thread. dests null means Destinations().
        public static List<LanServer> Find(int port, int timeoutMs, List<System.Net.IPAddress> dests)
        {
            var found = new List<LanServer>();
            byte[] g = Guid.NewGuid().ToByteArray();
            uint nonce = BitConverter.ToUInt32(g, 0);
            byte[] req = BuildRequest(nonce);
            if (dests == null) dests = Destinations();
            using (var u = new System.Net.Sockets.UdpClient(System.Net.Sockets.AddressFamily.InterNetwork))
            {
                u.EnableBroadcast = true;
                int sent = 0;
                foreach (var d in dests)
                {
                    try { if (u.Send(req, req.Length, new System.Net.IPEndPoint(d, port)) == req.Length) sent++; }
                    catch { }
                }
                if (sent == 0) return found;
                var sw = Stopwatch.StartNew();
                while (found.Count < MaxFound)
                {
                    long left = timeoutMs - sw.ElapsedMilliseconds;
                    if (left <= 0) break;
                    try
                    {
                        if (!u.Client.Poll((int)Math.Min(left, 100000) * 1000, System.Net.Sockets.SelectMode.SelectRead)) continue;
                        var from = new System.Net.IPEndPoint(System.Net.IPAddress.Any, 0);
                        byte[] buf = u.Receive(ref from);
                        var s = ParseReply(buf, buf.Length, nonce, from.Address.ToString());
                        if (s == null) continue;
                        bool dup = false;
                        foreach (var f in found) if (f.Ip == s.Ip && f.TcpPort == s.TcpPort) dup = true;
                        if (!dup) found.Add(s);
                    }
                    catch (System.Net.Sockets.SocketException) { } // e.g. a connection-reset report for an earlier send
                    catch (ObjectDisposedException) { break; }
                }
            }
            return found;
        }
    }

    class Preset { public string Label, Address, Name; }

    // ENHANCEMENT: the optional re-psn desktop app (the installer's unticked task "repsnapp"; installer/tools/stage_repsn_app.py): the
    // release's folder beside the launcher, kept as it is. The Online tab of an installed launcher opens re-psn-app.exe with the arguments "ui --browser": v0.9.0's run() (cmd/re-psn-app/main.go) takes flags only after the ui
    // subcommand (ui.go), a bare --browser is an unknown command (exit 2), and without --browser it hands the start to a re-psn-window.exe beside
    // it (window.go findWindowProgram), so with it the app always opens the player's web browser. The launcher does not wait for it and adds no
    // firewall rule. re-psn-app.exe needs re-psn-host.exe beside it; re-psn-window.exe is not shipped (the app opens the browser) and is ignored if present. Host test: launcher_repsn_app_test.py.
    enum RepsnAppState { Missing, Incomplete, Ready }

    static class RepsnApp
    {
        public const string Folder = "re-psn-app-v0.9.0-windows-amd64";   // the re-psn-app entry of installer/tools/toolchain.json
        public const string AppExe = "re-psn-app.exe";
        static readonly string[] Exes = { AppExe, "re-psn-host.exe" };

        public static string Dir(string root) { return Path.Combine(root, Folder); }

        // Missing: no app folder (the box was not ticked). Incomplete: the folder without both exes. Ready: re-psn-app.exe and re-psn-host.exe.
        public static RepsnAppState Find(string root)
        {
            string d = Dir(root);
            if (!Directory.Exists(d)) return RepsnAppState.Missing;
            foreach (string e in Exes)
                if (!File.Exists(Path.Combine(d, e))) return RepsnAppState.Incomplete;
            return RepsnAppState.Ready;
        }

        public static ProcessStartInfo StartInfo(string root)
        {
            string d = Dir(root);
            return new ProcessStartInfo { FileName = Path.Combine(d, AppExe), Arguments = "ui --browser", WorkingDirectory = d, UseShellExecute = false };
        }
    }

    class LauncherForm : Form, IMessageFilter
    {
        // ---- paths (the launcher sits in the PS3Recomp folder) ----
        readonly string root, here, iso, exe, elf, settingsFile, runDir, boostDir;
        readonly string gameProc;   // the game's process name (the exe's file name without .exe), for the "already running" check
        // Installed by setup or the portable zip (paths.txt / jsp-install.ini beside this exe): only the settings and
        // a Start Game button that hands over to jsp-launcher.exe (disc check, paths, boost); no CPU boost option.
        readonly bool installed;
        readonly string launcherExe;

        // ---- settings ----
        static readonly string[] ResNames = {
            "720p   (1280 x 720)   the PS3's own",
            "1440p  (2560 x 1440)",
            "4K     (3840 x 2160)",
            "5K     (5120 x 2880)   heavy, not tested yet",
        };
        readonly List<PadAction> kbActions = new List<PadAction>();    // Keyboard page
        readonly List<PadAction> kbmActions = new List<PadAction>();   // Keyboard & Mouse page
        readonly List<PadButton> padButtons = new List<PadButton>();   // Controller page
        static readonly string[] ModeIds = { "keyboard", "kbm", "controller" };
        static readonly string[] XButtons = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "LS", "RS", "START", "BACK", "DUP", "DDOWN", "DLEFT", "DRIGHT" };
        static readonly string[] XButtonNames = {
            "A", "B", "X", "Y", "LB  (left bumper)", "RB  (right bumper)", "LT  (left trigger)", "RT  (right trigger)",
            "LS  (left stick click)", "RS  (right stick click)", "Start / Menu", "Back / View",
            "D-pad up", "D-pad down", "D-pad left", "D-pad right" };
        double mouseSens = 1.0;
        bool refreshingPad;
        readonly List<string> otherLines = new List<string>();   // lines of play_settings.txt we do not own
        bool loading;
        string autoResNote;   // set by LoadSettings when it picked RES_SCALE for this screen (AutoRes, first launch)

        // ---- controls ----
        ComboBox resBox, winBox, modeBox, aaBox;
        ComboBox shadowBox, shadowRangeBox, modelDetailBox, objectDistBox;   // the Graphics tab
        static readonly string[] ShadowNames = {
            "Low      (the game's own: 2048 x 1024)",
            "Medium   (2x)",
            "High     (3x)",
            "Ultra    (4x)",
        };
        static readonly string[] ModelDetailIds = { "1", "2", "4" };          // MODEL_DETAIL
        static readonly string[] ObjectDistIds = { "0.75", "1", "2", "0" };   // OBJECT_DISTANCE (0 = never hidden)
        CheckBox fxFullBox;
        CheckBox statsBox;
        CheckBox fpsBox;
        ComboBox anisoBox, sharpBox;         // ANISO and SHARPEN for the game (toolkit patches 2520, 2519)
        static readonly string[] AnisoIds = { "1", "2", "4", "8", "16" };
        static readonly string[] SharpIds = { "0", "25", "50", "75", "100" };
        CheckBox pipeBox;   // PIPE for the game: two-thread drawing (toolkit patches 2912, 7907), on by default
        // HD textures P3: HD_TEXTURES for the game (on unless the file says 0), and the pack's status from jsp-launcher.exe --hdtex-status.
        CheckBox hdTexBox;
        Label hdTexStatus;
        LinkLabel hdTexLink;
        // The HD texture pack is hosted as release assets of the fork (volumes under 2 GB each, plus a .sha256 per volume).
        // The one place for its address: the release tag is set by the integration lane for each release. The release step must
        // attach the pack to that release, or the "Download..." link opens a release page without it.
        const string HdPackRepo = "jamesdwise45-spec/jsp-vs-ex";
        const string HdPackTag = "test-0.7.1-test17";
        static string HdPackPage() { return "https://github.com/" + HdPackRepo + "/releases/tag/" + HdPackTag; }
        CheckBox menuBox;   // MENU_PAGES for the game: the two-page Main Menu (and 3v3 with it), on by default; only the off choice is written
        CheckBox viewerBox; // MODEL_PREVIEW for the game: the 3D model on 1 Player Character Select, off by default
        CheckBox unlockBox;                  // ENHANCEMENT (opt-in): one start with everything unlocked; never saved to the settings file
        volatile bool unlockThisRun;
        string backupNote = "";              // what BackupSave did, written to the log once RunGame has opened it
        const string SaveName = "NPUB31647-B0";                          // US save folder (BLUS31519)
        static readonly string[] SaveNames = { SaveName, "NPEB02204-B0" };   // US, EU (BLES02136): the launcher does not know the disc's region
        static readonly string[] AaIds = { "off", "fxaa", "fxaa2", "smaa" };
        Panel kbPanel, kbmPanel, padPanel;
        TabControl tabs;
        public string ShotDir;
        TrackBar sensBar, hudBar;
        Label hudLabel;
        Label sensLabel, modeHelp;
        RadioButton rbWindow, rbFull;
        CheckBox boostOffBox;
        Label statusLabel, keysNotice;
        Button startBtn, exitBtn;
        PadAction capturing;

        // ---- running game ----
        Process game;
        volatile bool gameRunning, closingAfterGame;

        // The game exe setup placed in game\: paths.txt names it (EXE=jsp.exe on the current tree, EXE=JStarsRecomp.exe on the
        // legacy one; installer/tools/firstrun.py writes it). Without paths.txt: jsp.exe when that file is there.
        static string InstalledExeName(string root)
        {
            try
            {
                foreach (var line in File.ReadAllLines(Path.Combine(root, "paths.txt")))
                {
                    if (!line.StartsWith("EXE=")) continue;
                    var n = line.Substring(4).Trim();
                    if (n.Length > 0 && n.IndexOfAny(new[] { '\\', '/', ':' }) < 0) return n;
                }
            }
            catch { }
            return File.Exists(Path.Combine(root, "game", "jsp.exe")) ? "jsp.exe" : "JStarsRecomp.exe";
        }

        public LauncherForm()
        {
            root = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
            installed = File.Exists(Path.Combine(root, "jsp-launcher.exe")) &&
                        (File.Exists(Path.Combine(root, "paths.txt")) || File.Exists(Path.Combine(root, "jsp-install.ini")));
            if (installed)
            {
                here = root;
                iso = elf = boostDir = "";
                exe = Path.Combine(root, "game", InstalledExeName(root));   // jsp.exe on the current tree, JStarsRecomp.exe on the legacy one
                runDir = Path.Combine(root, @"game\run");
                launcherExe = Path.Combine(root, "jsp-launcher.exe");
                settingsFile = InstalledSettingsFile(root);
            }
            else
            {
                if (!Directory.Exists(Path.Combine(root, "jstars")) && Directory.Exists(Path.Combine(Path.GetDirectoryName(root), "jstars")))
                    root = Path.GetDirectoryName(root);   // run from the launcher folder itself
                here = Path.Combine(root, "jstars");
                iso = Path.Combine(root, @"RPCS3\games\J-Stars Victory Vs+.iso");
                exe = Path.Combine(here, @"port\build\JStarsRecomp.exe");
                elf = Path.Combine(here, "EBOOT.elf");
                settingsFile = Path.Combine(here, "play_settings.txt");
                runDir = Path.Combine(here, "run");
                boostDir = Path.Combine(root, @"tools\boost");
                launcherExe = "";
            }

            gameProc = Path.GetFileNameWithoutExtension(exe);
            AddKeyActions(kbActions);
            AddKeyActions(kbmActions);
            // Controller defaults as in cellPad.c (Xbox layout: A = Cross, B = Circle, ...).
            padButtons.Add(new PadButton("DPAD_UP", "D-pad up", "DUP"));
            padButtons.Add(new PadButton("DPAD_DOWN", "D-pad down", "DDOWN"));
            padButtons.Add(new PadButton("DPAD_LEFT", "D-pad left", "DLEFT"));
            padButtons.Add(new PadButton("DPAD_RIGHT", "D-pad right", "DRIGHT"));
            padButtons.Add(new PadButton("L1", "L1", "LB"));
            padButtons.Add(new PadButton("R1", "R1", "RB"));
            padButtons.Add(new PadButton("L2", "L2", "LT"));
            padButtons.Add(new PadButton("R2", "R2", "RT"));
            padButtons.Add(new PadButton("CROSS", "Cross  \u2715", "A"));
            padButtons.Add(new PadButton("CIRCLE", "Circle  \u25CB", "B"));
            padButtons.Add(new PadButton("SQUARE", "Square  \u25A1", "X"));
            padButtons.Add(new PadButton("TRIANGLE", "Triangle  \u25B3", "Y"));
            padButtons.Add(new PadButton("L3", "L3", "LS"));
            padButtons.Add(new PadButton("R3", "R3", "RS"));
            padButtons.Add(new PadButton("START", "Start", "START"));
            padButtons.Add(new PadButton("SELECT", "Select", "BACK"));

            BuildUi();
            loading = true;
            LoadSettings();
            LoadOnline();
            loading = false;
            PresetInit();   // the Remaster look box follows what was loaded (block "Remaster preset (form)")
            Shown += delegate { RefreshHdTexStatus(); };   // HD textures P3: the pack status once the window exists
            if (autoResNote == null) autoResNote = AutoRes.SafeNote(otherLines);   // the last start stepped an automatic resolution down
            if (autoResNote != null) Status(autoResNote);
            RefreshKeyBoxes();
            RefreshPadBoxes();
            CheckGameReadsKeys();
            Application.AddMessageFilter(this);   // mouse clicks become bindings on the Keyboard & Mouse page
        }

        // The file jsp-launcher.exe reads (installer/launcher/launcher.c, same order): the install folder's play_settings.txt
        // when settings_here.txt marks it, when it already exists or when the install is portable; else the per-user data folder.
        static string InstalledSettingsFile(string dir)
        {
            string local = Path.Combine(dir, "play_settings.txt");
            bool portable = false;
            try
            {
                string ini = Path.Combine(dir, "jsp-install.ini");
                if (File.Exists(ini))
                    foreach (string line in File.ReadAllLines(ini))
                        if (line.Replace(" ", "").ToLowerInvariant() == "portable=1") portable = true;
            }
            catch { }
            if (portable || File.Exists(local) || File.Exists(Path.Combine(dir, "settings_here.txt"))) return local;
            string data = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "JSP Fan Revival");
            try { Directory.CreateDirectory(data); } catch { }
            return Path.Combine(data, "play_settings.txt");
        }

        protected override void OnShown(EventArgs e)
        {
            base.OnShown(e);
            if (ShotDir == null) return;
            loading = true;   // switching pages below must not save anything
            int mode = modeBox.SelectedIndex;
            Directory.CreateDirectory(ShotDir);
            Shot("display", 0, -1);
            Shot("graphics", 1, -1);
            Shot("controls_keyboard", 2, 0);
            Shot("controls_kbm", 2, 1);
            Shot("controls_controller", 2, 2);
            Shot("cheats", 3, -1);
            Shot("online", tabs.TabPages.Count - 1, -1);
            modeBox.SelectedIndex = mode;
            Close();
        }

        void Shot(string name, int tab, int mode)
        {
            tabs.SelectedIndex = tab;
            if (mode >= 0) modeBox.SelectedIndex = mode;
            Application.DoEvents(); Thread.Sleep(300); Application.DoEvents();
            using (var bmp = new Bitmap(Width, Height))
            {
                DrawToBitmap(bmp, new Rectangle(0, 0, Width, Height));
                bmp.Save(Path.Combine(ShotDir, "launcher_" + name + ".png"));
            }
        }

        // Keys as in cellPad.c today (PAD_KEYS_SPLIT=1).
        static void AddKeyActions(List<PadAction> set)
        {
            set.Add(new PadAction("LSTICK_UP", "Left stick up", Keys.Up));
            set.Add(new PadAction("LSTICK_DOWN", "Left stick down", Keys.Down));
            set.Add(new PadAction("LSTICK_LEFT", "Left stick left", Keys.Left));
            set.Add(new PadAction("LSTICK_RIGHT", "Left stick right", Keys.Right));
            set.Add(new PadAction("DPAD_UP", "D-pad up", Keys.I));
            set.Add(new PadAction("DPAD_DOWN", "D-pad down", Keys.K));
            set.Add(new PadAction("DPAD_LEFT", "D-pad left", Keys.J));
            set.Add(new PadAction("DPAD_RIGHT", "D-pad right", Keys.L));
            set.Add(new PadAction("CROSS", "Cross  \u2715", Keys.Z));
            set.Add(new PadAction("CIRCLE", "Circle  \u25CB", Keys.X));
            set.Add(new PadAction("SQUARE", "Square  \u25A1", Keys.A));
            set.Add(new PadAction("TRIANGLE", "Triangle  \u25B3", Keys.S));
            set.Add(new PadAction("L1", "L1", Keys.Q));
            set.Add(new PadAction("R1", "R1", Keys.W));
            set.Add(new PadAction("L2", "L2", Keys.D1));
            set.Add(new PadAction("R2", "R2", Keys.D2));
            set.Add(new PadAction("L3", "L3", Keys.D3));
            set.Add(new PadAction("R3", "R3", Keys.D4));
            set.Add(new PadAction("START", "Start", Keys.Return));
            set.Add(new PadAction("SELECT", "Select", Keys.Tab));
            foreach (PadAction a in set) a.Set = set;
        }

        // =====================================================================
        // UI
        // =====================================================================

        static readonly Color Accent = Color.FromArgb(232, 96, 28);
        static readonly Color HeaderBack = Color.FromArgb(28, 30, 38);

        // Layout is written for 96 dpi (100 %); S() scales it to the screen's DPI.
        // Fonts are in points and scale by themselves.
        float dpiScale = 1F;
        int S(int v) { return (int)Math.Round(v * dpiScale); }
        Point P(int x, int y) { return new Point(S(x), S(y)); }
        Size Z(int w, int h) { return new Size(S(w), S(h)); }

        void BuildUi()
        {
            SuspendLayout();
            AutoScaleMode = AutoScaleMode.None;   // layout below is in 96-dpi units, scaled by S()
            using (Graphics g = CreateGraphics()) dpiScale = g.DpiX / 96F;
            Font = new Font("Segoe UI", 9F);
            Text = "J-Stars Victory VS+";
            ClientSize = Z(640, 748);
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.CenterScreen;
            KeyPreview = true;
            try { if (File.Exists(exe)) Icon = Icon.ExtractAssociatedIcon(exe); } catch { }

            // Header
            var header = new Panel { BackColor = HeaderBack, Location = P(0, 0), Size = Z(640, 64) };
            var title = new Label {
                Text = "J-STARS VICTORY VS+", ForeColor = Color.White, AutoSize = true,
                Font = new Font("Segoe UI", 18F, FontStyle.Bold), Location = P(16, 8) };
            var sub = new Label {
                Text = "PC port launcher", ForeColor = Color.FromArgb(255, 170, 120), AutoSize = true,
                Font = new Font("Segoe UI", 9F), Location = P(19, 41) };
            header.Controls.Add(title); header.Controls.Add(sub);
            // The project mark (the ASCII star with the J, drawn by installer/tools/installer_art.py into jsp-launcher.ico,
            // which setup puts next to this exe) at the header's right end; nothing is shown when the file is not there.
            try {
                string ico = Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), "jsp-launcher.ico");
                if (File.Exists(ico))
                    using (var mark = new Icon(ico, S(48), S(48)))
                        header.Controls.Add(new PictureBox { Image = mark.ToBitmap(), SizeMode = PictureBoxSizeMode.Zoom,
                            BackColor = HeaderBack, Location = P(640 - 64, 8), Size = Z(48, 48) });
            } catch { }
            Controls.Add(header);

            tabs = new TabControl { Location = P(12, 76), Size = Z(616, 604) };
            tabs.TabPages.Add(BuildDisplayTab());
            tabs.TabPages.Add(BuildGraphicsTab());
            tabs.TabPages.Add(BuildControlsTab());
            tabs.TabPages.Add(BuildCheatsTab());
            tabs.TabPages.Add(BuildOnlineTab());
            Controls.Add(tabs);

            // Bottom bar
            statusLabel = new Label { Location = P(14, 700), Size = Z(340, 36), Text = "Ready.", TextAlign = ContentAlignment.MiddleLeft };
            startBtn = new Button {
                Text = "Start Game", Location = P(366, 696), Size = Z(150, 40),
                BackColor = Accent, ForeColor = Color.White, FlatStyle = FlatStyle.Flat,
                Font = new Font("Segoe UI", 11F, FontStyle.Bold) };
            startBtn.FlatAppearance.BorderSize = 0;
            startBtn.Click += delegate { StartGame(); };
            exitBtn = new Button { Text = "Exit", Location = P(526, 696), Size = Z(100, 40), Font = new Font("Segoe UI", 10F) };
            exitBtn.Click += delegate { Close(); };
            Controls.Add(statusLabel); Controls.Add(startBtn); Controls.Add(exitBtn);
            AcceptButton = null;   // Enter must stay bindable on the Controls page

            ResumeLayout(false);
        }

        TabPage BuildDisplayTab()
        {
            var p = new TabPage("Display") { Padding = new Padding(12) };
            int y = 16;

            p.Controls.Add(new Label { Text = "Render resolution", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            resBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360), Font = new Font("Consolas", 9.5F) };
            resBox.Items.AddRange(ResNames);
            resBox.SelectedIndexChanged += delegate { if (!loading) AutoRes.PlayerChose(otherLines); SaveIfReady(); };   // the player chose: no safe mode
            p.Controls.Add(resBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "The size the game draws at. The game can only scale 720p by whole steps,\r\nso these are all the sizes it can render. Higher looks sharper and needs more GPU.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 48;

            p.Controls.Add(new Label { Text = "Display mode", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            rbWindow = new RadioButton { Text = "Window", Location = P(16, y), AutoSize = true };
            rbFull = new RadioButton { Text = "Fullscreen (borderless; F11 switches in the game)", Location = P(110, y), AutoSize = true };
            rbWindow.CheckedChanged += delegate { winBox.Enabled = rbWindow.Checked; SaveIfReady(); };
            p.Controls.Add(rbWindow); p.Controls.Add(rbFull);
            // RefreshMatch (toolkit 8051): a screen at a rate uneven for 30 fps (144, 165, 75 Hz ...) gets a short note beside
            // "Display mode" and a one-click "Fullscreen (smoothest)" (FULLSCREEN=1 and REFRESH_MATCH=auto), on rows the tab already has.
            string refreshNote = RefreshMatch.Note(RefreshMatch.CurrentHz());
            if (refreshNote != null)
            {
                p.Controls.Add(new Label { Text = refreshNote, Location = P(110, y - 20), AutoSize = true, ForeColor = Color.DarkGoldenrod, Font = new Font("Segoe UI", 8F) });
                var smoothLink = new LinkLabel { Text = "Fullscreen (smoothest)", Location = P(450, y + 2), AutoSize = true };
                smoothLink.LinkClicked += delegate { RefreshMatch.UseSmoothest(otherLines); rbFull.Checked = true; SaveIfReady();
                    Status("Fullscreen (smoothest): while the game is in front it sets the screen to an even refresh rate, then puts yours back."); };
                p.Controls.Add(smoothLink);
            }
            y += 34;

            p.Controls.Add(new Label { Text = "Window size", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            winBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360) };
            winBox.Items.Add("Same as render resolution (shrunk to fit the screen)");
            foreach (Size s in WindowSizes()) winBox.Items.Add(s.Width + " x " + s.Height);
            winBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(winBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Only used in a window. Lists every 16:9 size your screens offer. A window\r\nbigger than the screen is shrunk to fit. You can also drag the window edges in the game.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 52;

            // TITLE_STATS for the game: FPS, draw count and size after the window title (off in an install, on in the hand-built tree).
            statsBox = new CheckBox { Text = "Show FPS in the window title", Location = P(16, y), AutoSize = true, Checked = !installed };
            statsBox.CheckedChanged += delegate { SaveIfReady(); };
            p.Controls.Add(statsBox);
            // FPS_COUNTER for the game: frames per second, small, in the bottom-left corner. Same row, so the window keeps its size.
            fpsBox = new CheckBox { Text = "FPS counter (bottom left, US disc)", Location = P(300, y), AutoSize = true, Checked = false };
            fpsBox.CheckedChanged += delegate { SaveIfReady(); };
            p.Controls.Add(fpsBox);
            y += 32;

            // PIPE for the game: the drawing work runs on a second thread (toolkit patches 2912, 7907). On by default.
            pipeBox = new CheckBox { Text = "Two-thread drawing", Location = P(16, y), AutoSize = true, Checked = true };
            pipeBox.CheckedChanged += delegate { SaveIfReady(); };
            p.Controls.Add(pipeBox);
            p.Controls.Add(new Label {
                Text = "Uses one more CPU core; helps in busy fights. Off = one drawing thread.",
                Location = P(170, y + 2), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;

            // MENU_PAGES for the game: the two-page Main Menu, which also brings 3v3 Free Battle. On by default; unticked writes MENU_PAGES=0.
            menuBox = new CheckBox { Text = "Two-page Main Menu and 3v3", Location = P(16, y), AutoSize = true, Checked = true };
            menuBox.CheckedChanged += delegate { SaveIfReady(); };
            menuBox.CheckedChanged += delegate { if (onlineState != null) ShowOnlineState(); };   // FIX: the Online tab's menu path follows it
            p.Controls.Add(menuBox);
            p.Controls.Add(new Label {
                Text = "Off = the game's own Main Menu, and no 3v3. US disc only for now (not on the EU disc yet).",
                Location = P(250, y + 2), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;

            // MODEL_PREVIEW for the game: the fighter's 3D model in place of the face grid on 1 Player Character Select. Off by default.
            viewerBox = new CheckBox { Text = "Model viewer", Location = P(16, y), AutoSize = true, Checked = false };
            viewerBox.CheckedChanged += delegate { SaveIfReady(); };
            p.Controls.Add(viewerBox);
            p.Controls.Add(new Label {
                Text = "The fighter's 3D model on 1 Player Character Select (Left / Right to choose).",
                Location = P(170, y + 2), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;

            boostOffBox = new CheckBox { Text = "Turn CPU boost off again when the game closes (keeps the PC cool)", Location = P(16, y), AutoSize = true, Checked = true };
            boostOffBox.CheckedChanged += delegate { SaveIfReady(); };
            if (!installed)   // the CPU boost option is for the hand-built tree only
            {
                p.Controls.Add(boostOffBox);
                y += 24;
                p.Controls.Add(new Label {
                    Text = "Boost is always turned on while the game runs.",
                    Location = P(34, y), AutoSize = true, ForeColor = SystemColors.GrayText });
                y += 36;
            }

            // UI_SCALE=0.50..1.00 for the game; the bar counts in 5 % steps (10..20).
            p.Controls.Add(new Label { Text = "Fight HUD size", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            hudBar = new TrackBar { Location = P(12, y), Size = Z(300, 30), Minimum = 10, Maximum = 20, Value = 20,
                                    SmallChange = 1, LargeChange = 1, TickFrequency = 1, TickStyle = TickStyle.BottomRight };
            hudLabel = new Label { Location = P(318, y + 6), AutoSize = true, Text = "100%" };
            hudBar.ValueChanged += delegate { hudLabel.Text = (hudBar.Value * 5) + "%"; SaveIfReady(); };
            p.Controls.Add(hudBar); p.Controls.Add(hudLabel);
            y += 46;
            p.Controls.Add(new Label {
                Text = "Shrinks the health bars and other fight HUD, from 50% to 100% (the original size). US disc only for now.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;

            // AA_MODE for the game: fights only, on the 3D picture before the HUD is drawn.
            p.Controls.Add(new Label { Text = "Edge smoothing", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            aaBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(220) };
            aaBox.Items.AddRange(new object[] { "Off", "FXAA", "FXAA, stronger", "SMAA" });
            aaBox.SelectedIndex = 1;
            aaBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(aaBox);
            fxFullBox = new CheckBox { Text = "Full-size smoke and effects", Location = P(250, y + 2), AutoSize = true, Checked = true };
            fxFullBox.CheckedChanged += delegate { SaveIfReady(); };
            p.Controls.Add(fxFullBox);
            y += 30;
            p.Controls.Add(new Label {
                Text = "In fights only. The HUD, text and menus stay sharp. US disc only for now (not on the EU disc yet).",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;
            // ANISO for the game: sharper textures on floors and far ground. SHARPEN: a sharpen pass on the fight picture.
            p.Controls.Add(new Label { Text = "Texture filtering", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            p.Controls.Add(new Label { Text = "Sharpening", Location = P(250, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            anisoBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(220) };
            anisoBox.Items.AddRange(new object[] { "The game's own", "Anisotropic 2x", "Anisotropic 4x", "Anisotropic 8x", "Anisotropic 16x" });
            anisoBox.SelectedIndex = 4;
            anisoBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(anisoBox);
            sharpBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(250, y), Width = S(160) };
            sharpBox.Items.AddRange(new object[] { "Off", "Light", "Medium", "Strong", "Strongest" });
            sharpBox.SelectedIndex = 2;
            sharpBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(sharpBox);
            y += 30;
            p.Controls.Add(new Label {
                Text = "Texture filtering keeps floors and far ground sharp at flat angles. Sharpening is for fights only (US disc only for now).",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;
            // HD_TEXTURES: the disc-locked HD texture pack in <install>\hdtex\ (next start). The status line is jsp-launcher.exe's.
            hdTexBox = new CheckBox { Text = "HD textures", Location = P(16, y), AutoSize = true, Checked = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) };
            hdTexBox.CheckedChanged += delegate { SaveIfReady(); RefreshHdTexStatus(); };
            p.Controls.Add(hdTexBox);
            hdTexLink = new LinkLabel { Text = "Download...", Location = P(250, y + 2), AutoSize = true, Visible = false };
            hdTexLink.LinkClicked += delegate { try { Process.Start(HdPackPage()); } catch (Exception) { } };
            p.Controls.Add(hdTexLink);
            y += 24;
            hdTexStatus = new Label { Text = installed ? "Checking the HD texture pack..." : "HD textures need the installed game (jsp-launcher.exe).",
                                      Location = P(34, y), AutoSize = true, ForeColor = SystemColors.GrayText };
            p.Controls.Add(hdTexStatus);
            y += 22;
            p.Controls.Add(new Label {
                Text = "Upscaled textures from the HD pack, unlocked by your own game disc (US disc only for now). Takes effect at the next start.",
                Location = P(34, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            return p;
        }

        // ENHANCEMENT (opt-in, off by default): "Unlock everything". JSP_UNLOCK_ALL=1 makes the game edit its loaded save
        // (see installer\port\jsp\jsp_unlock.cpp). The game writes the unlocks into the save itself and cannot undo them,
        // so Start Game first copies the save folder, refuses to start if that fails, and the box unticks after one start.
        TabPage BuildCheatsTab()
        {
            var p = new TabPage("Cheats") { Padding = new Padding(12) };
            int y = 16;
            unlockBox = new CheckBox { Text = "Unlock everything (cheat)", Location = P(16, y), AutoSize = true, Checked = false };
            p.Controls.Add(unlockBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Next start only: backs up your save first; cannot be undone except by restoring the backup.\r\n" +
                       "US disc only for now: not available on the EU disc yet (the game leaves the save as it is).",
                Location = P(34, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 34;
            p.Controls.Add(new Label {
                Text = "All cards, J-Points, characters, supports, titles, icons, decks and coins are unlocked in the save\r\n" +
                       "the game has loaded, and the game writes them out itself at its next save. The backup is the save folder\r\n" +
                       "(" + string.Join(" or ", SaveNames) + ") copied beside it as BACKUP-<folder>-<date>-<time>.\r\n" +
                       "Unlocked titles and icons are visible to online opponents; accepted online for now, which may change\r\n" +
                       "when online play is ready. To undo it, close the game and put the backup folder back under the\r\n" +
                       "original name.",
                Location = P(34, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            return p;
        }

        // The save folders this port may use (the game's data folder is <hdd0>_gamedata; the plain hdd0 layout is checked too).
        string[] SaveFolders()
        {
            string hdd0 = Hdd0Dir();
            var l = new System.Collections.Generic.List<string>();
            foreach (string n in SaveNames)
            {
                l.Add(Path.Combine(hdd0 + "_gamedata", @"dev_hdd0\home\00000001\savedata\" + n));
                l.Add(Path.Combine(hdd0, @"home\00000001\savedata\" + n));
            }
            return l.ToArray();
        }

        // True when the game has run here before: it wrote its own data, the <hdd0>_gamedata folder (created by the game's runtime,
        // not by this launcher) or its first-boot data install <hdd0>\game\<id>-INSTALL.
        bool GameRanBefore()
        {
            string hdd0 = Hdd0Dir();
            if (Directory.Exists(hdd0 + "_gamedata")) return true;
            string g = Path.Combine(hdd0, "game");
            return Directory.Exists(g) && Directory.GetDirectories(g, "*-INSTALL").Length > 0;
        }

        static void CopyTree(string from, string to)
        {
            Directory.CreateDirectory(to);
            foreach (string f in Directory.GetFiles(from)) File.Copy(f, Path.Combine(to, Path.GetFileName(f)), false);
            foreach (string d in Directory.GetDirectories(from)) CopyTree(d, Path.Combine(to, Path.GetFileName(d)));
        }

        static long TreeBytes(string dir, out int files)
        {
            long n = 0; files = 0;
            foreach (string f in Directory.GetFiles(dir, "*", SearchOption.AllDirectories)) { n += new FileInfo(f).Length; files++; }
            return n;
        }

        // Copies every existing save folder to a dated folder beside it and checks the copy (file count and bytes).
        // Returns null when the backup is made (or the game has never run here, so there is no save yet), otherwise the reason it
        // failed: the game must not start then. Also refused: the game has run before (GameRanBefore) but no save folder is found.
        // The folder names are the US and the EU save folder (NPEB02204-B0, the string in the EU program).
        string BackupSave()
        {
            string stamp = DateTime.Now.ToString("yyyyMMdd-HHmmss");
            bool any = false;
            backupNote = "";
            foreach (string src in SaveFolders())
            {
                if (!Directory.Exists(src)) continue;
                string dst = Path.Combine(Path.GetDirectoryName(src), "BACKUP-" + Path.GetFileName(src) + "-" + stamp);
                try
                {
                    if (Directory.Exists(dst)) throw new IOException("the folder " + dst + " exists already");
                    CopyTree(src, dst);
                    int fa, fb;
                    long a = TreeBytes(src, out fa), b = TreeBytes(dst, out fb);
                    if (fa != fb || a != b) throw new IOException("the copy differs from the save (" + fa + " files, " + a + " bytes; copy " + fb + ", " + b + ")");
                    backupNote += "Save backup: " + dst + " (" + fb + " files, " + b + " bytes). ";
                    any = true;
                }
                catch (Exception ex)
                {
                    try { if (Directory.Exists(dst)) Directory.Delete(dst, true); } catch { }
                    return "Could not back up the save (" + src + "): " + ex.Message;
                }
            }
            if (!any && GameRanBefore())
                return "The game has been run before, but no save folder was found, so there is nothing to back up and the cheat is not started. Looked for:\n" +
                       string.Join("\n", SaveFolders()) + "\n\nStart the game without the cheat and let it save once, or put your save folder there.";
            if (!any) backupNote = "Save backup: the game has not run here yet, no save folder, nothing to back up.";
            return null;
        }

        // The game's hdd0 folder: PS3_HDD0_ROOT of paths.txt in an installed tree (@APP@ = the install folder, as in
        // installer/launcher/launcher.c), else the per-user data folder; <tree>\jstars\hdd0 in the hand-built tree.
        string Hdd0Dir()
        {
            if (!installed) return Path.Combine(here, "hdd0");
            try
            {
                string f = Path.Combine(root, "paths.txt");
                if (File.Exists(f))
                    foreach (string line in File.ReadAllLines(f))
                    {
                        if (!line.StartsWith("PS3_HDD0_ROOT=")) continue;
                        string v = line.Substring(14).Trim();
                        if (v.StartsWith("@APP@")) v = root + v.Substring(5);
                        if (v.Length > 0) return v.Replace('/', '\\').TrimEnd('\\');
                    }
            }
            catch { }
            return Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "JSP Fan Revival"), "hdd0");
        }

        // Graphics: shadow quality and distance, model detail, object draw distance. The game reads the four keys from its
        // environment or through the settings file (SHADOW_SCALE in the toolkit's D3D12 backend, the others in
        // installer/port/jsp/jsp_game.cpp); installer/port/jsp/jsp_settings.h lists the same keys and values.
        TabPage BuildGraphicsTab()
        {
            var p = new TabPage("Graphics") { Padding = new Padding(12), AutoScroll = true };
            int y = 16;
            y = PresetRow(p, y);   // the Remaster look preset (block "Remaster preset (form)" below)
            p.Controls.Add(new Label { Text = "Shadows", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            shadowBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360) };
            shadowBox.Items.AddRange(ShadowNames);
            shadowBox.SelectedIndex = 1;
            shadowBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(shadowBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Sharper, steadier shadows on characters and stages. Higher costs a little GPU.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;
            p.Controls.Add(new Label { Text = "Shadow distance", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            shadowRangeBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360) };
            shadowRangeBox.Items.AddRange(new object[] { "Normal   (the game's own)", "Far      (2x: shadows reach further)" });
            shadowRangeBox.SelectedIndex = 0;
            shadowRangeBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(shadowRangeBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Far keeps buildings', plants' and other fighters' shadows sharp further away. US disc only for now.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;
            p.Controls.Add(new Label { Text = "Model detail", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            modelDetailBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360) };
            modelDetailBox.Items.AddRange(new object[] { "Normal   (the game's own)", "High     (full detail 2x further)", "Ultra    (full detail 4x further)" });
            modelDetailBox.SelectedIndex = 0;
            modelDetailBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(modelDetailBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Characters and stage models keep their detailed version further from the camera. US disc only for now.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 30;
            p.Controls.Add(new Label { Text = "Object draw distance", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            objectDistBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(16, y), Width = S(360) };
            objectDistBox.Items.AddRange(new object[] { "Near     (a little closer than the game)", "Normal   (the game's own)", "Far      (2x)", "Max      (objects never disappear)" });
            objectDistBox.SelectedIndex = 1;
            objectDistBox.SelectedIndexChanged += delegate { SaveIfReady(); };
            p.Controls.Add(objectDistBox);
            y += 28;
            p.Controls.Add(new Label {
                Text = "Map objects (plants, props) that the game hides when the camera is far from them. US disc only for now.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            return p;
        }

        // ---- Remaster preset (form): one box on the Graphics tab that turns the approved remaster look on or back to stock
        // (graphics lane 1). The keys and the on/stock/custom rule are in RemasterPreset (after the AutoRes block). The preset's
        // own keys live in otherLines; it also makes sure of the two window options it needs (Full-size effects on, Shadows
        // Medium or higher) but never lowers or clears them on the way back to stock. Changing either shows "Custom".
        CheckBox presetBox;
        Label presetNote;
        int PresetRow(TabPage p, int y)
        {
            p.Controls.Add(new Label { Text = "Look", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 22;
            presetBox = new CheckBox { Text = "Remaster (recommended)", Location = P(16, y), AutoSize = true, AutoCheck = false };
            presetBox.Click += delegate {
                if (loading) return;
                bool on = PresetState() != RemasterPreset.On;   // Stock or Custom: one click turns the whole preset on; On: back to stock
                foreach (string k in RemasterPreset.Keys) OtherSet(k, on ? RemasterPreset.Value(k) : null);
                if (on)
                {
                    loading = true;   // one save below, not one per box
                    fxFullBox.Checked = true;
                    if (shadowBox.SelectedIndex + 1 < RemasterPreset.MinShadowScale) shadowBox.SelectedIndex = RemasterPreset.MinShadowScale - 1;
                    loading = false;
                }
                SaveSettings();
                PresetShow();
            };
            p.Controls.Add(presetBox);
            y += 24;
            presetNote = new Label { Location = P(16, y), Size = Z(560, 36), ForeColor = SystemColors.GrayText };
            p.Controls.Add(presetNote);
            return y + 44;
        }
        void PresetInit()   // after LoadSettings: show the state, and follow the two window options the preset needs
        {
            fxFullBox.CheckedChanged += delegate { PresetShow(); };
            shadowBox.SelectedIndexChanged += delegate { PresetShow(); };
            PresetShow();
        }
        int PresetState()
        {
            return RemasterPreset.State(delegate(string k) {
                string v = null;
                foreach (string l in otherLines) if (l.StartsWith(k + "=", StringComparison.OrdinalIgnoreCase)) v = l.Substring(k.Length + 1).Trim();
                return v;
            }, fxFullBox.Checked, shadowBox.SelectedIndex + 1);
        }
        void PresetShow()
        {
            if (presetBox == null) return;
            int st = PresetState();
            presetBox.CheckState = st == RemasterPreset.On ? CheckState.Checked : st == RemasterPreset.Custom ? CheckState.Indeterminate : CheckState.Unchecked;
            presetNote.Text = st == RemasterPreset.On ? "On: richer colour, soft glow and lighting, smoother edges, cel shading, effects and shadows. Click to go back to the game's own look."
                            : st == RemasterPreset.Custom ? "Custom: some of its options were changed. Click to turn the whole preset on."
                            : "Off: the game's own look. Click for richer colour, soft glow and lighting, smoother edges, cel shading, effects and shadows.";
        }
        // ---- end Remaster preset (form)

        TabPage BuildControlsTab()
        {
            var p = new TabPage("Controls") { Padding = new Padding(12) };
            p.Controls.Add(new Label { Text = "Play with", Location = P(12, 13), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            modeBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(84, 10), Width = S(220) };
            modeBox.Items.AddRange(new object[] { "Keyboard", "Keyboard & Mouse", "Controller" });
            modeBox.SelectedIndexChanged += delegate { capturing = null; ShowModePanel(); SaveIfReady(); };
            p.Controls.Add(modeBox);
            modeHelp = new Label { Location = P(12, 42), Size = Z(590, 34) };
            p.Controls.Add(modeHelp);

            kbPanel = BuildKeyPanel(kbActions, false);
            kbmPanel = BuildKeyPanel(kbmActions, true);
            padPanel = BuildPadPanel();
            foreach (Panel x in new Panel[] { kbPanel, kbmPanel, padPanel })
            {
                x.Location = P(0, 80); x.Size = Z(604, 300); x.Visible = false;
                p.Controls.Add(x);
            }

            var reset = new Button { Text = "Reset to defaults", Location = P(12, 388), Size = Z(140, 28) };
            reset.Click += delegate {
                capturing = null;
                if (Mode == 2) foreach (PadButton b in padButtons) b.Value = b.Default;
                else foreach (PadAction a in CurrentKeys()) a.Vk = a.DefaultVk;
                if (Mode == 1) sensBar.Value = 4;
                RefreshKeyBoxes(); RefreshPadBoxes(); SaveIfReady();
            };
            p.Controls.Add(reset);
            keysNotice = new Label { Location = P(162, 386), Size = Z(430, 36), ForeColor = Color.FromArgb(170, 90, 0) };
            p.Controls.Add(keysNotice);
            return p;
        }

        // Two columns: movement on the left, buttons on the right.
        Panel BuildKeyPanel(List<PadAction> set, bool mouse)
        {
            var panel = new Panel();
            int[] colX = { 12, 310 };
            int rowH = 24, left = 0, right = 0;
            foreach (PadAction a in set)
            {
                bool move = a.Id.StartsWith("LSTICK") || a.Id.StartsWith("DPAD");
                int col = move ? 0 : 1;
                int row = move ? left++ : right++;
                if (move && row == 4) { left++; row++; }   // gap between stick and d-pad
                int x = colX[col], y = row * rowH;
                panel.Controls.Add(new Label { Text = a.Label, Location = P(x, y + 3), Size = Z(120, 20) });
                var box = new Button { Location = P(x + 124, y), Size = Z(150, 22), Tag = a, TabStop = false };
                box.Click += KeyBox_Click;
                a.Box = box;
                panel.Controls.Add(box);
            }
            if (mouse)
            {
                int y = 9 * rowH + 6;
                panel.Controls.Add(new Label { Text = "Camera (right stick)", Location = P(12, y), Size = Z(120, 20) });
                panel.Controls.Add(new Label { Text = "move the mouse", Location = P(136, y), AutoSize = true, ForeColor = SystemColors.GrayText });
                y += 30;
                panel.Controls.Add(new Label { Text = "Mouse speed", Location = P(12, y), Size = Z(110, 20) });
                sensBar = new TrackBar { Location = P(120, y - 6), Size = Z(130, 30), Minimum = 1, Maximum = 20, Value = 4, TickStyle = TickStyle.None, TabStop = false };
                sensLabel = new Label { Location = P(254, y), AutoSize = true };
                sensBar.ValueChanged += delegate {
                    mouseSens = sensBar.Value / 4.0;
                    sensLabel.Text = mouseSens.ToString("0.00", System.Globalization.CultureInfo.InvariantCulture) + "x";
                    SaveIfReady();
                };
                sensLabel.Text = "1.00x";
                panel.Controls.Add(sensBar); panel.Controls.Add(sensLabel);
            }
            return panel;
        }

        // D-pad and shoulder buttons on the left, face and other buttons on the right.
        Panel BuildPadPanel()
        {
            var panel = new Panel();
            int rowH = 24;
            for (int i = 0; i < padButtons.Count; i++)
            {
                PadButton b = padButtons[i];
                int col = i < 8 ? 0 : 1;
                int row = i < 8 ? (i < 4 ? i : i + 1) : i - 8;   // gap between d-pad and shoulders
                int x = col == 0 ? 12 : 310, y = row * rowH;
                panel.Controls.Add(new Label { Text = b.Label, Location = P(x, y + 3), Size = Z(120, 20) });
                var box = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Location = P(x + 124, y), Width = S(150), Tag = b, TabStop = false };
                box.Items.AddRange(XButtonNames);
                box.SelectedIndexChanged += PadBox_Changed;
                b.Box = box;
                panel.Controls.Add(box);
            }
            panel.Controls.Add(new Label {
                Text = "Both sticks work as on the controller and cannot be changed here.",
                Location = P(12, 9 * rowH + 10), AutoSize = true, ForeColor = SystemColors.GrayText });
            return panel;
        }

        int Mode { get { return Math.Max(0, modeBox.SelectedIndex); } }
        List<PadAction> CurrentKeys() { return Mode == 1 ? kbmActions : kbActions; }

        void ShowModePanel()
        {
            kbPanel.Visible = Mode == 0; kbmPanel.Visible = Mode == 1; padPanel.Visible = Mode == 2;
            string[] help = {
                "Keyboard only: the mouse does nothing in the game. Click a box, then press the key you want.\r\n" +
                "Esc cancels. Esc (quit) and F11 (fullscreen) are kept by the game. A key already in use swaps places.",
                "Keys and mouse buttons. Click a box, then press a key or click a mouse button (left, right, middle,\r\n" +
                "side buttons). Esc cancels. Moving the mouse turns the camera. A key already in use swaps places.",
                "An Xbox-style controller. For each PS3 button, pick the controller button that presses it.\r\n" +
                "A button already in use swaps places.",
            };
            modeHelp.Text = help[Mode];
            RefreshKeyBoxes();
            UpdateNotice();
        }

        // Every 16:9 mode the connected screens report, plus the usual 16:9 sizes
        // that fit the biggest screen.
        static List<Size> WindowSizes()
        {
            var set = new SortedSet<long>();
            int maxW = 0, maxH = 0;
            foreach (Screen s in Screen.AllScreens)
            {
                var dm = new DEVMODE(); dm.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
                for (int i = 0; EnumDisplaySettings(s.DeviceName, i, ref dm); i++)
                {
                    int w = dm.dmPelsWidth, h = dm.dmPelsHeight;
                    if (w > maxW) { maxW = w; maxH = h; }
                    if (w * 9 == h * 16 && w >= 640) set.Add((long)w << 32 | (uint)h);
                }
            }
            int[] common = { 1280, 1600, 1920, 2560, 3200, 3840, 5120 };
            foreach (int w in common)
                if (maxW == 0 || (w <= maxW && w * 9 / 16 <= Math.Max(maxH, 720))) set.Add((long)w << 32 | (uint)(w * 9 / 16));
            var list = new List<Size>();
            foreach (long v in set) list.Add(new Size((int)(v >> 32), (int)(v & 0xffffffff)));
            return list;
        }

        // =====================================================================
        // Key bindings
        // =====================================================================

        void KeyBox_Click(object sender, EventArgs e)
        {
            capturing = (PadAction)((Button)sender).Tag;
            RefreshKeyBoxes();
        }

        // ProcessCmdKey sees arrows, Tab and Enter, which KeyDown on a button never gets.
        protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
        {
            if (capturing != null)
            {
                Keys k = keyData & Keys.KeyCode;
                if (k == Keys.Escape) { capturing = null; RefreshKeyBoxes(); return true; }
                if (k == Keys.F11) { statusLabel.Text = "F11 is kept for fullscreen in the game."; return true; }
                if (k == Keys.LWin || k == Keys.RWin || k == Keys.Apps) return true;
                int vk = (int)k;
                if (k == Keys.LShiftKey || k == Keys.RShiftKey) vk = (int)Keys.ShiftKey;
                if (k == Keys.LControlKey || k == Keys.RControlKey) vk = (int)Keys.ControlKey;
                if (k == Keys.LMenu || k == Keys.RMenu) vk = (int)Keys.Menu;
                BindCaptured(vk);
                return true;
            }
            return base.ProcessCmdKey(ref msg, keyData);
        }

        // On the Keyboard & Mouse page, while a box waits for input, a mouse click
        // anywhere in the launcher becomes the binding (and does nothing else).
        public bool PreFilterMessage(ref Message m)
        {
            if (capturing == null || capturing.Set != kbmActions) return false;
            int vk;
            switch (m.Msg)
            {
                case 0x0201: vk = 0x01; break;   // WM_LBUTTONDOWN -> VK_LBUTTON
                case 0x0204: vk = 0x02; break;   // WM_RBUTTONDOWN -> VK_RBUTTON
                case 0x0207: vk = 0x04; break;   // WM_MBUTTONDOWN -> VK_MBUTTON
                case 0x020B: vk = ((m.WParam.ToInt64() >> 16) & 0xffff) == 1 ? 0x05 : 0x06; break;   // WM_XBUTTONDOWN
                default: return false;
            }
            BindCaptured(vk);
            return true;
        }

        void BindCaptured(int vk)
        {
            PadAction a = capturing;
            foreach (PadAction o in a.Set)
                if (o != a && o.Vk == vk) o.Vk = a.Vk;   // swap with whoever had that key
            a.Vk = vk;
            capturing = null;
            RefreshKeyBoxes(); SaveIfReady();
        }

        void RefreshKeyBoxes()
        {
            foreach (List<PadAction> set in new List<PadAction>[] { kbActions, kbmActions })
                foreach (PadAction a in set)
                {
                    bool cap = a == capturing;
                    a.Box.Text = cap ? (set == kbmActions ? "key or mouse button..." : "press a key...") : KeyName(a.Vk);
                    a.Box.BackColor = cap ? Color.FromArgb(255, 226, 200) : (a.Vk != a.DefaultVk ? Color.FromArgb(232, 240, 255) : SystemColors.Control);
                    a.Box.UseVisualStyleBackColor = !cap && a.Vk == a.DefaultVk;
                }
        }

        void PadBox_Changed(object sender, EventArgs e)
        {
            if (refreshingPad) return;
            var box = (ComboBox)sender;
            var b = (PadButton)box.Tag;
            if (box.SelectedIndex < 0) return;
            string v = XButtons[box.SelectedIndex];
            foreach (PadButton o in padButtons)
                if (o != b && o.Value == v) o.Value = b.Value;   // swap with whoever had that button
            b.Value = v;
            RefreshPadBoxes(); SaveIfReady();
        }

        void RefreshPadBoxes()
        {
            refreshingPad = true;
            foreach (PadButton b in padButtons)
            {
                b.Box.SelectedIndex = Array.IndexOf(XButtons, b.Value);
                b.Box.BackColor = b.Value != b.Default ? Color.FromArgb(232, 240, 255) : SystemColors.Window;
            }
            refreshingPad = false;
        }

        static string KeyName(int vk)
        {
            Keys k = (Keys)vk;
            switch (k)
            {
                case Keys.LButton: return "Left mouse";
                case Keys.RButton: return "Right mouse";
                case Keys.MButton: return "Middle mouse";
                case Keys.XButton1: return "Mouse side (back)";
                case Keys.XButton2: return "Mouse side (forward)";
                case Keys.Up: return "Up arrow";
                case Keys.Down: return "Down arrow";
                case Keys.Left: return "Left arrow";
                case Keys.Right: return "Right arrow";
                case Keys.Return: return "Enter";
                case Keys.Space: return "Space";
                case Keys.Back: return "Backspace";
                case Keys.ShiftKey: return "Shift";
                case Keys.ControlKey: return "Ctrl";
                case Keys.Menu: return "Alt";
                case Keys.Capital: return "Caps Lock";
                case Keys.Prior: return "Page Up";
                case Keys.Next: return "Page Down";
                case Keys.OemMinus: return "-";
                case Keys.Oemplus: return "=";
                case Keys.Oemcomma: return ",";
                case Keys.OemPeriod: return ".";
            }
            if (k >= Keys.D0 && k <= Keys.D9) return ((char)('0' + (k - Keys.D0))).ToString();
            if (k >= Keys.NumPad0 && k <= Keys.NumPad9) return "Num " + (k - Keys.NumPad0);
            if (k >= Keys.A && k <= Keys.Z) return ((char)vk).ToString();
            string s = vk >= 0xBA && vk <= 0xE2 ? MapKeyName(vk) : null;   // punctuation: the label on this layout
            return s ?? k.ToString();
        }

        // The key's own label on this keyboard layout (for the OEM punctuation keys).
        [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint mapType);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetKeyNameText(int lParam, StringBuilder buf, int size);
        static string MapKeyName(int vk)
        {
            uint sc = MapVirtualKey((uint)vk, 0);
            if (sc == 0) return null;
            var sb = new StringBuilder(64);
            return GetKeyNameText((int)(sc << 16), sb, sb.Capacity) > 0 ? sb.ToString() : null;
        }

        // Which settings this game build reads: look for the setting names
        // ("PAD_KEY_%s", "INPUT_MODE", "PAD_BTN_%s" in cellPad.c) inside the game exe.
        bool gameHasKeys = true, gameHasMouse = true, gameHasPadMap = true;
        void CheckGameReadsKeys()
        {
            keysNotice.Text = "";
            var t = new Thread(delegate () {
                bool k = false, m = false, b = false;
                try {
                    if (File.Exists(exe))
                    {
                        k = FileContains(exe, Encoding.ASCII.GetBytes("PAD_KEY_"));
                        m = FileContains(exe, Encoding.ASCII.GetBytes("INPUT_MODE"));
                        b = FileContains(exe, Encoding.ASCII.GetBytes("PAD_BTN_"));
                    }
                } catch { }
                try { BeginInvoke((MethodInvoker)delegate { gameHasKeys = k; gameHasMouse = m; gameHasPadMap = b; UpdateNotice(); }); } catch { }
            });
            t.IsBackground = true; t.Start();
        }

        void UpdateNotice()
        {
            if (keysNotice == null) return;
            const string later = " Your choices are saved\r\nand work after the next game update.";
            if (Mode == 0) keysNotice.Text = gameHasKeys ? "" : "This game build does not read key changes yet." + later;
            else if (Mode == 1) keysNotice.Text = gameHasMouse && gameHasKeys ? "" : "This game build has no mouse support yet." + later;
            else keysNotice.Text = gameHasPadMap ? "" : "This game build does not read controller changes yet." + later;
        }

        static bool FileContains(string path, byte[] needle)
        {
            var buf = new byte[1 << 20];
            using (var f = File.OpenRead(path))
            {
                int keep = 0, n;
                while ((n = f.Read(buf, keep, buf.Length - keep)) > 0)
                {
                    int len = keep + n;
                    for (int i = 0; i + needle.Length <= len; i++)
                    {
                        if (buf[i] != needle[0]) continue;
                        int j = 1;
                        while (j < needle.Length && buf[i + j] == needle[j]) j++;
                        if (j == needle.Length) return true;
                    }
                    keep = Math.Min(needle.Length - 1, len);
                    Buffer.BlockCopy(buf, len - keep, buf, 0, keep);
                }
            }
            return false;
        }

        // =====================================================================
        // Online tab: repsn.ini and community.ini in the shared folder (OnlineIni). Not part of play_settings.txt, and
        // the launcher sets no online environment variable for the game: the game reads the files itself (a variable
        // set by hand still wins there). Keys that belong to the game itself are never shown or written here.
        // =====================================================================
        RadioButton rbOnOff, rbOnRepsn, rbOnComm;
        TextBox repsnServerBox, repsnNameBox, presetLabelBox, presetAddrBox, presetNameBox;
        ListBox presetList;
        Button lanBtn, presetAddBtn, presetUpdBtn, presetDelBtn, presetActiveBtn, onlineSaveBtn;
        Label onlineMsg, onlineWhere, onlineState;
        Panel repsnPanel, commPanel;
        // ENHANCEMENT (Online Battle + rollback, the tester default): the game's own Online Battle > Friendly Match over re-psn, and our rollback runs the
        // fight (the game pairs the two players by their room; jsp_net_online.h NC_NATIVE). The two boxes are play_settings.txt lines that jsp-launcher.exe
        // turns into environment variables: JSP_ROLLBACK (1 = the lobby start, no role key) and JSP_ROLLBACK_RELAY. They must be in the environment when the
        // game starts (its thread registry reads JSP_ROLLBACK before any game code runs), so they are settings lines and not a default inside the game.
        CheckBox rollbackBox, relayBox;
        Button publicSrvBtn;
        bool onlineFresh;   // neither file existed: the first start; online stays Off until the player picks a method and saves
        // FIX (review): no built-in server. A package may ship one service, <install folder>\online-service.ini (installer/tools/firstrun.py SERVICE_FILE
        // and read_service; none in this repository). FIX (offer only): that file only OFFERS the service. Nothing is written or turned on (no repsn.ini,
        // no rollback line, no JSP_DISCORD_APP_ID) until the player clicks the "Use <label>" button at the top of this tab (UseService); the first run
        // and LoadOnline never apply it. Without a valid file the button is hidden.
        Label serviceNote, serviceUseNote;
        Button serviceUseBtn;
        string serviceServer, serviceLabel, serviceAppId;
        bool serviceTest, serviceRollback, serviceRelay;

        // Reads online-service.ini with the rules of firstrun.py read_service (untrusted input: 64 KB, only these keys); an invalid file offers nothing.
        void LoadService()
        {
            serviceServer = serviceLabel = serviceAppId = null; serviceTest = false; serviceRollback = serviceRelay = true;
            OnlineIni si;
            if (OnlineIni.Load(Path.Combine(root, "online-service.ini"), out si) != null || !si.Exists) return;
            string s = (si.Get("repsn", "server") ?? "").Trim(), l = (si.Get("service", "label") ?? "").Trim(), app = (si.Get("discord", "app_id") ?? "").Trim();
            if (!ServiceHostOk(s) || !OnlineIni.ValidAddress(s) || l.Length < 1 || l.Length > 64 || app.Length > 20) return;
            foreach (char c in l) if (c < ' ' || c > '~') return;
            foreach (char c in app) if (c < '0' || c > '9') return;
            serviceServer = s; serviceLabel = l; serviceAppId = app;
            serviceTest = si.Get("service", "test_build") == "1";
            serviceRollback = si.Get("repsn", "rollback") != "0"; serviceRelay = si.Get("repsn", "relay") != "0";
        }

        // [repsn] server= as firstrun.py _SERVICE_HOST: a letter or digit first and last, letters, digits, '.' and '-' between, 253 at most;
        // an optional :port of 1 to 65535.
        static bool ServiceHostOk(string a)
        {
            string host = a;
            int c = a.IndexOf(':');
            if (c >= 0)
            {
                host = a.Substring(0, c);
                string ps = a.Substring(c + 1);
                int port;
                if (ps.Length < 1 || ps.Length > 5) return false;
                foreach (char ch in ps) if (ch < '0' || ch > '9') return false;
                if (!int.TryParse(ps, out port) || port < 1 || port > 65535) return false;
            }
            if (host.Length < 1 || host.Length > 253) return false;
            for (int i = 0; i < host.Length; i++)
            {
                char ch = host[i];
                bool an = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
                if (!an && (i == 0 || i == host.Length - 1 || (ch != '.' && ch != '-'))) return false;
            }
            return true;
        }

        // The button's text; firstrun.py (service_button), the setup finish page and the guide use the same words.
        string ServiceButtonText() { return "Use " + serviceLabel + (serviceTest ? " (TEST BUILD)" : ""); }

        string ServiceOfferText()
        {
            return "This build offers " + (serviceTest ? "a TEST BUILD online service" : "an online service") + ". Nothing is set up until you click: the click turns on " +
                "re-psn with its server and rollback for Online Battle" + (serviceAppId.Length > 0 ? ", and Discord Rich Presence" : "") +
                ". Settings you already have are kept.";
        }

        // jsp-install.ini [install] portable=1 (the rule of OnlineIni.SharedDir and firstrun.py is_portable).
        static bool PortableInstall(string dir)
        {
            try
            {
                string ini = Path.Combine(dir, "jsp-install.ini");
                if (File.Exists(ini))
                    foreach (string line in File.ReadAllLines(ini))
                        if (line.Replace(" ", "").ToLowerInvariant() == "portable=1") return true;
            }
            catch { }
            return false;
        }

        // The game's own repsn.ini (firstrun.py looked there too): <install folder>\game\ when portable, else %APPDATA%\JSP Fan Revival\.
        string GameRepsnPath()
        {
            return PortableInstall(root) ? Path.Combine(Path.Combine(root, "game"), "repsn.ini")
                : Path.Combine(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "JSP Fan Revival"), "repsn.ini");
        }

        // A "KEY=" line of play_settings.txt (read like SettingsValue) or of the lines this window writes back to it (otherLines).
        bool SettingsHas(string key)
        {
            if (SettingsValue(key) != null) return true;
            foreach (string l in otherLines) if (l.StartsWith(key + "=", StringComparison.OrdinalIgnoreCase)) return true;
            return false;
        }

        // The value of a "KEY=" line: the lines this window writes back (otherLines) first, else play_settings.txt (SettingsValue); null = no line.
        string SettingsGet(string key)
        {
            string v = null;
            foreach (string l in otherLines) if (l.StartsWith(key + "=", StringComparison.OrdinalIgnoreCase)) v = l.Substring(key.Length + 1);
            if (v == null) v = SettingsValue(key);
            return v == null ? null : v.Trim();
        }

        // FIX (test15 lane 2, upgrade from test14): the Discord choices this click keeps. test14's Online Settings wrote JSP_DISCORD=1 (Restore
        // defaults, or the row Off then On) when that line did nothing, so a JSP_DISCORD line that is not 0 is no choice and no longer blocks the
        // service's Discord. Kept: the player's own JSP_DISCORD_APP_ID, JSP_DISCORD=0 (off), and test15's opt-in line JSP_DISCORD_SERVICE (1 = on
        // already, 0 = turned off in the game's Online Settings). Nothing is turned on here; only the click below adds the app id.
        bool DiscordChoiceKept()
        {
            return SettingsHas("JSP_DISCORD_APP_ID") || SettingsHas("JSP_DISCORD_SERVICE") || SettingsGet("JSP_DISCORD") == "0";
        }

        // FIX (offer only): the one click that turns the offered service on, called only from serviceUseBtn's Click. It does what the first run did on its
        // own before (firstrun.py online_defaults), only where nothing is set:
        //   repsn.ini in the shared folder (re-psn on, the service's server, the online name of the tab or a random Player name) when no repsn.ini or
        //   community.ini exists in the shared folder and the game has no repsn.ini of its own;
        //   when this click turned re-psn on and the service keeps rollback: JSP_ROLLBACK=1 and JSP_ROLLBACK_RELAY (the service's relay), unless the
        //   settings file has a JSP_ROLLBACK line or a rollback role key;
        //   JSP_DISCORD_APP_ID when the service names a Discord application and the player made no Discord choice (DiscordChoiceKept: no
        //   JSP_DISCORD_APP_ID or JSP_DISCORD_SERVICE line, JSP_DISCORD not 0; test14's dormant JSP_DISCORD=1 is no choice).
        // Existing settings are never changed. The settings lines go through otherLines and SaveSettings, like the tab's own save. The launcher does not know
        // the disc's region: on an EU disc the game itself refuses the rollback takeover and plays its own netcode (as with the Rollback box).
        void UseService()
        {
            LoadService();   // read again: the button shows the file as it was when the window opened
            if (serviceServer == null) { MessageBox.Show(this, "online-service.ini is gone or no longer valid. Nothing was changed.", Text); return; }
            string name = serviceLabel + (serviceTest ? " (TEST BUILD)" : "");
            var done = new List<string>();
            var kept = new List<string>();
            var added = new List<string>();
            var present = new List<string>();
            foreach (string f in new string[] { RepsnPath(), CommunityPath(), GameRepsnPath() })
                if (File.Exists(f)) present.Add(f);
            bool repsnOn = false, inUse = false;
            if (present.Count > 0)
            {
                OnlineIni cur;
                if (OnlineIni.Load(RepsnPath(), out cur) == null && cur.Get("repsn", "enabled") == "1"
                    && string.Equals(cur.Get("repsn", "server") ?? "", serviceServer, StringComparison.OrdinalIgnoreCase)) inUse = true;
                kept.Add("your online settings (" + string.Join(", ", present.ToArray()) + ")");
            }
            else
            {
                OnlineIni ri;
                string e = OnlineIni.Load(RepsnPath(), out ri);
                string rname = repsnNameBox.Text.Trim();
                if (!OnlineIni.ValidName(rname)) rname = "Player" + new Random().Next(1000, 10000);
                if (e == null)
                {
                    ri.SetPreamble("; re-psn server settings. Written by the launcher when the player clicked \"" + ServiceButtonText() + "\" (online-service.ini); the game reads it.");
                    ri.Set("repsn", "enabled", "1");
                    ri.Set("repsn", "server", serviceServer);
                    ri.Set("repsn", "name", rname);
                    e = ri.Save();
                }
                if (e != null) { onlineMsg.ForeColor = Color.Firebrick; onlineMsg.Text = e; MessageBox.Show(this, "Nothing was turned on: " + e, Text); return; }
                repsnOn = true;
                done.Add("Online is on: " + name + " (re-psn, server " + serviceServer + "), online name " + rname + " (you can change it in this tab).");
            }
            if (repsnOn)
            {
                bool role = false;
                foreach (string k in RollbackRoleKeys) if (SettingsHas(k)) role = true;
                if (!serviceRollback) done.Add("This service keeps rollback off: Online Battle uses the game's own netcode.");
                else if (SettingsHas("JSP_ROLLBACK")) kept.Add("your rollback setting (JSP_ROLLBACK)");
                else if (role) kept.Add("your rollback start-up session (a rollback role key), so rollback for Online Battle stays off");
                else
                {
                    bool relay = !SettingsHas("JSP_ROLLBACK_RELAY");
                    OtherSet("JSP_ROLLBACK", "1"); added.Add("JSP_ROLLBACK");
                    if (relay) { OtherSet("JSP_ROLLBACK_RELAY", serviceRelay ? "1" : "0"); added.Add("JSP_ROLLBACK_RELAY"); }
                    else kept.Add("your relay setting (JSP_ROLLBACK_RELAY)");
                    done.Add("Rollback for Online Battle is on" + (relay && serviceRelay ? ", with the server's relay when the two PCs cannot connect directly." : "."));
                }
            }
            // FIX (review): Discord comes with the service only when this click turned the service on; with the player's own online settings kept, the
            // service's app id is not added either.
            if (serviceAppId.Length > 0 && repsnOn)
            {
                if (DiscordChoiceKept()) kept.Add("your Discord setting");
                else { OtherSet("JSP_DISCORD_APP_ID", serviceAppId); added.Add("JSP_DISCORD_APP_ID"); done.Add("Discord Rich Presence is on (Discord shows what you play)."); }
            }
            string lost = null;
            if (added.Count > 0)
            {
                SaveSettings();
                foreach (string k in added) if (SettingsValue(k) == null) lost = lost == null ? k : lost + ", " + k;
            }
            if (repsnOn || added.Count > 0) LoadOnline();
            string msg = inUse ? name + " is already on. Nothing was changed." : done.Count > 0 ? string.Join("\r\n", done.ToArray()) : "Nothing was changed.";
            if (lost != null) msg += "\r\n\r\nThe settings file could not be saved (" + lost + "): " + settingsFile;
            if (kept.Count > 0 && !inUse) msg += "\r\n\r\nKept as they are: " + string.Join("; ", kept.ToArray()) + ".";
            if (present.Count > 0 && !inUse)
                msg += "\r\n\r\nTo use " + name + " instead of your online settings: press Build's server below, then Save online settings.";
            if (repsnOn) msg += "\r\n\r\nTo play: Main Menu > Battle Modes > Online Battle > Friendly Match (2 vs 2).";
            onlineMsg.ForeColor = SystemColors.GrayText;
            onlineMsg.Text = repsnOn ? "Saved. " + name + " is on." : inUse ? name + " is already on." : "Your online settings are kept.";
            MessageBox.Show(this, msg, Text);
        }
        static readonly string[] RollbackRoleKeys = { "JSP_ROLLBACK_LISTEN", "JSP_ROLLBACK_JOIN", "JSP_ROLLBACK_VIA", "JSP_ROLLBACK_BENCH" };
        readonly List<Preset> presets = new List<Preset>();
        readonly List<string> loadedLabels = new List<string>();
        string activeLabel = "";
        bool onlineDirty;

        string RepsnPath() { return Path.Combine(OnlineIni.SharedDir(root), "repsn.ini"); }
        string CommunityPath() { return Path.Combine(OnlineIni.SharedDir(root), "community.ini"); }

        TabPage BuildOnlineTab()
        {
            var p = new TabPage("Online") { Padding = new Padding(12), AutoScroll = true };
            int y = 16;
            p.Controls.Add(new Label { Text = "Online play", Location = P(16, y), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            y += 24;
            rbOnOff = new RadioButton { Text = "Off", Location = P(16, y), AutoSize = true, Checked = true };
            rbOnRepsn = new RadioButton { Text = "re-psn", Location = P(90, y), AutoSize = true };
            rbOnComm = new RadioButton { Text = "Community server", Location = P(180, y), AutoSize = true };
            EventHandler pick = delegate { OnlineChanged(); };
            rbOnOff.CheckedChanged += pick; rbOnRepsn.CheckedChanged += pick; rbOnComm.CheckedChanged += pick;
            p.Controls.Add(rbOnOff); p.Controls.Add(rbOnRepsn); p.Controls.Add(rbOnComm);
            y += 26;
            p.Controls.Add(new Label {
                Text = "re-psn is the online server for Online Battle. Only one is used; choosing one turns the other off when you save.",
                Location = P(16, y), AutoSize = true, ForeColor = SystemColors.GrayText });
            y += 24;
            onlineState = new Label { Location = P(16, y), Size = Z(700, 36), Font = new Font("Segoe UI", 9F, FontStyle.Bold) };
            p.Controls.Add(onlineState);
            y += 44;
            // FIX (offer only): the service this build offers, turned on with one click (UseService); hidden without a valid online-service.ini
            LoadService();
            serviceUseBtn = new Button { Text = serviceServer == null ? "" : ServiceButtonText(), Location = P(16, y), AutoSize = true, MinimumSize = Z(220, 30),
                Font = new Font("Segoe UI", 9F, FontStyle.Bold), UseMnemonic = false, Visible = serviceServer != null };
            serviceUseBtn.Click += delegate {   // FIX (test6 tester run): a second click queued while the first one ran (its message box open) ran UseService
                // again and showed "is already on. Nothing was changed." although the first click had just turned it on. One click at a time.
                if (!serviceUseBtn.Enabled) return;
                serviceUseBtn.Enabled = false;
                try { UseService(); } finally { Application.DoEvents(); serviceUseBtn.Enabled = true; }
            };
            p.Controls.Add(serviceUseBtn);
            serviceUseNote = new Label { Text = serviceServer == null ? "" : ServiceOfferText(), Location = P(16, y + 36), Size = Z(700, 36),
                ForeColor = SystemColors.GrayText, UseMnemonic = false, Visible = serviceServer != null };
            p.Controls.Add(serviceUseNote);
            if (serviceServer != null) y += 80;

            repsnPanel = new Panel { Location = P(0, y), Size = Z(730, 214) };
            repsnPanel.Controls.Add(new Label { Text = "Online server (re-psn)", Location = P(16, 0), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            repsnPanel.Controls.Add(new Label { Text = "Server", Location = P(16, 28), Size = Z(110, 20) });
            repsnServerBox = new TextBox { Location = P(130, 25), Width = S(260), MaxLength = 260 };
            repsnServerBox.TextChanged += delegate { OnlineChanged(); };
            repsnPanel.Controls.Add(repsnServerBox);
            repsnPanel.Controls.Add(new Label { Text = "host or host:port, port 36100 when left out", Location = P(400, 28), AutoSize = true, ForeColor = SystemColors.GrayText });
            repsnPanel.Controls.Add(new Label { Text = "Online name", Location = P(16, 60), Size = Z(110, 20) });
            repsnNameBox = new TextBox { Location = P(130, 57), Width = S(160), MaxLength = 16 };
            repsnNameBox.TextChanged += delegate { OnlineChanged(); };
            repsnPanel.Controls.Add(repsnNameBox);
            repsnPanel.Controls.Add(new Label { Text = "3 to 16 of A-Z a-z 0-9 _ -, starting with a letter", Location = P(300, 60), AutoSize = true, ForeColor = SystemColors.GrayText });
            lanBtn = new Button { Text = "Find on LAN", Location = P(130, 92), Size = Z(110, 28) };
            lanBtn.Click += delegate { FindOnLan(); };
            repsnPanel.Controls.Add(lanBtn);
            repsnPanel.Controls.Add(new Label { Text = "looks for a re-psn server started with -discover on this network", Location = P(250, 98), AutoSize = true, ForeColor = SystemColors.GrayText });
            publicSrvBtn = new Button { Text = "Build's server", Location = P(130, 126), Size = Z(110, 28), Visible = serviceServer != null };
            publicSrvBtn.Click += delegate {
                if (serviceServer == null) return;
                rbOnRepsn.Checked = true; repsnServerBox.Text = serviceServer;
                PresetMsg("Server set to " + serviceLabel + (serviceTest ? " (TEST BUILD)" : "") + ". Not saved yet.");
            };
            repsnPanel.Controls.Add(publicSrvBtn);
            serviceNote = new Label { Text = serviceServer == null ? "" : serviceLabel + (serviceTest ? " (TEST BUILD)" : "") + ", the server this build names",
                Location = P(250, 132), AutoSize = true, ForeColor = SystemColors.GrayText, Visible = serviceServer != null };
            repsnPanel.Controls.Add(serviceNote);
            rollbackBox = new CheckBox { Text = "Rollback netcode for Online Battle fights (recommended; US disc only for now, the EU disc plays the game's own netcode)", Location = P(16, 162), AutoSize = true };
            rollbackBox.CheckedChanged += delegate { OnlineChanged(); };
            repsnPanel.Controls.Add(rollbackBox);
            relayBox = new CheckBox { Text = "If the two PCs cannot connect directly, pass the match through the server (relay)", Location = P(16, 186), AutoSize = true };
            relayBox.CheckedChanged += delegate { OnlineChanged(); };
            repsnPanel.Controls.Add(relayBox);
            p.Controls.Add(repsnPanel);
            y += 224;

            commPanel = new Panel { Location = P(0, y), Size = Z(730, 300) };
            commPanel.Controls.Add(new Label { Text = "Community server", Location = P(16, 0), AutoSize = true, Font = new Font("Segoe UI", 9F, FontStyle.Bold) });
            commPanel.Controls.Add(new Label {
                Text = "Features that exist only in this port do not work on a community server.",
                Location = P(16, 22), AutoSize = true, ForeColor = SystemColors.GrayText });
            presetList = new ListBox { Location = P(16, 50), Size = Z(330, 150), Font = new Font("Consolas", 9F) };
            presetList.SelectedIndexChanged += delegate { PresetPicked(); };
            commPanel.Controls.Add(presetList);
            commPanel.Controls.Add(new Label { Text = "Preset name", Location = P(366, 53), Size = Z(90, 20) });
            presetLabelBox = new TextBox { Location = P(460, 50), Width = S(200), MaxLength = 32 };
            commPanel.Controls.Add(presetLabelBox);
            commPanel.Controls.Add(new Label { Text = "Address", Location = P(366, 85), Size = Z(90, 20) });
            presetAddrBox = new TextBox { Location = P(460, 82), Width = S(200), MaxLength = 260 };
            commPanel.Controls.Add(presetAddrBox);
            commPanel.Controls.Add(new Label { Text = "Online name", Location = P(366, 117), Size = Z(90, 20) });
            presetNameBox = new TextBox { Location = P(460, 114), Width = S(160), MaxLength = 16 };
            commPanel.Controls.Add(presetNameBox);
            presetAddBtn = new Button { Text = "Add", Location = P(366, 150), Size = Z(70, 28) };
            presetUpdBtn = new Button { Text = "Update", Location = P(442, 150), Size = Z(70, 28) };
            presetDelBtn = new Button { Text = "Delete", Location = P(518, 150), Size = Z(70, 28) };
            presetActiveBtn = new Button { Text = "Use this one", Location = P(366, 184), Size = Z(110, 28) };
            presetAddBtn.Click += delegate { PresetAdd(); };
            presetUpdBtn.Click += delegate { PresetUpdate(); };
            presetDelBtn.Click += delegate { PresetDelete(); };
            presetActiveBtn.Click += delegate { PresetUse(); };
            commPanel.Controls.Add(presetAddBtn); commPanel.Controls.Add(presetUpdBtn);
            commPanel.Controls.Add(presetDelBtn); commPanel.Controls.Add(presetActiveBtn);
            commPanel.Controls.Add(new Label {
                Text = "The preset marked * is the one used. Presets are kept in community.ini;\r\nthe launcher ships none.",
                Location = P(16, 208), AutoSize = true, ForeColor = SystemColors.GrayText });
            p.Controls.Add(commPanel);
            y += 296;

            onlineSaveBtn = new Button { Text = "Save online settings", Location = P(16, y), Size = Z(170, 30) };
            onlineSaveBtn.Click += delegate {
                string err = SaveOnline();
                if (err != null) MessageBox.Show(this, err, Text);
            };
            p.Controls.Add(onlineSaveBtn);
            // ENHANCEMENT: the optional re-psn desktop app, only in an installed launcher and only when setup copied it (box ticked).
            // A row of its own under the save row; the tab scrolls.
            RepsnAppState repsnState = installed ? RepsnApp.Find(root) : RepsnAppState.Missing;
            if (repsnState != RepsnAppState.Missing)
            {
                var appBtn = new Button { Text = "Open the re-psn app", Location = P(16, y + 76), Size = Z(150, 28), Enabled = repsnState == RepsnAppState.Ready };
                appBtn.Click += delegate { OpenRepsnApp(); };
                p.Controls.Add(appBtn);
                p.Controls.Add(new Label {
                    Text = repsnState == RepsnAppState.Ready ? RepsnAppNote
                        : "The re-psn app folder (" + RepsnApp.Folder + ") is incomplete: reinstall with the option ticked.",
                    Location = P(16, y + 110), Size = Z(700, 60), ForeColor = SystemColors.GrayText });
            }
            onlineMsg = new Label { Location = P(196, y + 2), Size = Z(520, 40), ForeColor = Color.FromArgb(170, 90, 0) };
            p.Controls.Add(onlineMsg);
            onlineWhere = new Label { Location = P(16, y + 44), Size = Z(700, 20), ForeColor = SystemColors.GrayText };
            p.Controls.Add(onlineWhere);
            return p;
        }

        // ENHANCEMENT: the re-psn desktop app's caveats, the same words as the installer's tasks page (installer/jsp.iss).
        const string RepsnAppNote = "re-psn desktop app: pre-release, and the app is partial / in progress. Play first, host if it works for you. " +
            "It is unsigned, so Windows SmartScreen may warn. Hosting from it on native Windows is not verified (tested only under Wine). " +
            "There is no public server and no accounts: each host is a private server for friends. The game connects without the app. It opens in your web browser.";

        // Opens re-psn-app.exe with "ui --browser" (the web browser start; see RepsnApp) and does not wait for it; it runs on its own and the launcher sends it nothing else.
        void OpenRepsnApp()
        {
            if (RepsnApp.Find(root) != RepsnAppState.Ready)
            {
                MessageBox.Show(this, "The re-psn app is not complete in " + RepsnApp.Dir(root) + ": reinstall with the option ticked.", Text);
                return;
            }
            try
            {
                using (Process.Start(RepsnApp.StartInfo(root))) { }
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, "Could not start the re-psn app: " + ex.Message, Text);
            }
        }

        // Find on LAN: the search runs on a worker thread for about 1.2 s (LanDiscover), the result comes back on the UI thread.
        const int LanTimeoutMs = 1200;

        void FindOnLan()
        {
            lanBtn.Enabled = false;
            PresetMsg("Looking for a server on this network...");
            var t = new Thread(delegate () {
                List<LanServer> r = null; bool fail = false;
                try { r = LanDiscover.Find(LanDiscover.DefaultPort, LanTimeoutMs, null); } catch { fail = true; }
                try { BeginInvoke((MethodInvoker)delegate { LanDone(r, fail); }); } catch { }
            });
            t.IsBackground = true;
            t.Start();
        }

        static string LanLine(LanServer s)
        {
            return (s.Name.Length > 0 ? s.Name : "(no name)") + "  " + s.Ip + ":" + s.TcpPort + "  players " + s.Players
                + "  relay " + (s.Relay ? "yes" : "no") + "  version " + (s.Version.Length > 0 ? s.Version : "?");
        }

        void LanDone(List<LanServer> r, bool fail)
        {
            lanBtn.Enabled = true;
            if (fail) { PresetMsg("The search could not be run (network error)."); return; }
            var ok = new List<LanServer>();
            if (r != null) foreach (var s in r) if (OnlineIni.ValidAddress(s.Ip + ":" + s.TcpPort)) ok.Add(s);
            if (ok.Count == 0)
            {
                PresetMsg("No server found on this network. The host must start re-psn with -discover, and both PCs must be on the same network.");
                return;
            }
            LanServer pick = ok[0];
            if (ok.Count > 1)
            {
                pick = PickLanServer(ok);
                if (pick == null) { PresetMsg("Found " + ok.Count + " servers; none chosen."); return; }
            }
            repsnServerBox.Text = pick.Ip + ":" + pick.TcpPort;
            PresetMsg("Server set: " + LanLine(pick) + ". Not saved yet.");
        }

        LanServer PickLanServer(List<LanServer> list)
        {
            using (var f = new Form())
            {
                f.Text = "Servers on this network";
                f.FormBorderStyle = FormBorderStyle.FixedDialog; f.StartPosition = FormStartPosition.CenterParent;
                f.MinimizeBox = false; f.MaximizeBox = false; f.ShowInTaskbar = false;
                f.ClientSize = Z(560, 220);
                var lb = new ListBox { Location = P(10, 10), Size = Z(540, 160) };
                foreach (var s in list) lb.Items.Add(LanLine(s));
                lb.SelectedIndex = 0;
                var ok = new Button { Text = "Use this server", Location = P(330, 180), Size = Z(130, 28), DialogResult = DialogResult.OK };
                var cancel = new Button { Text = "Cancel", Location = P(470, 180), Size = Z(80, 28), DialogResult = DialogResult.Cancel };
                lb.DoubleClick += delegate { if (lb.SelectedIndex >= 0) f.DialogResult = DialogResult.OK; };
                f.Controls.Add(lb); f.Controls.Add(ok); f.Controls.Add(cancel);
                f.AcceptButton = ok; f.CancelButton = cancel;
                if (f.ShowDialog(this) == DialogResult.OK && lb.SelectedIndex >= 0) return list[lb.SelectedIndex];
                return null;
            }
        }

        int OnlineMethod() { return rbOnRepsn.Checked ? 1 : rbOnComm.Checked ? 2 : 0; }

        void OnlineChanged()
        {
            commPanel.Enabled = rbOnComm.Checked;
            rollbackBox.Enabled = rbOnRepsn.Checked; relayBox.Enabled = rbOnRepsn.Checked && rollbackBox.Checked;
            ShowOnlineState();
            if (loading) return;
            onlineDirty = true;
            onlineMsg.ForeColor = Color.FromArgb(170, 90, 0);
            onlineMsg.Text = "Not saved yet.";
        }

        void RefreshPresetList()
        {
            int sel = presetList.SelectedIndex;
            presetList.Items.Clear();
            foreach (Preset q in presets)
                presetList.Items.Add((string.Equals(q.Label, activeLabel, StringComparison.OrdinalIgnoreCase) ? "* " : "  ") + q.Label + "  " + q.Address);
            if (sel >= 0 && sel < presetList.Items.Count) presetList.SelectedIndex = sel;
        }

        void PresetPicked()
        {
            int i = presetList.SelectedIndex;
            if (i < 0 || i >= presets.Count) return;
            presetLabelBox.Text = presets[i].Label; presetAddrBox.Text = presets[i].Address; presetNameBox.Text = presets[i].Name;
        }

        // null when the three boxes hold a good preset, else what is wrong; except = index being edited
        string PresetFieldsProblem(int except)
        {
            string l = presetLabelBox.Text.Trim(), a = presetAddrBox.Text.Trim(), n = presetNameBox.Text.Trim();
            if (!OnlineIni.ValidLabel(l)) return "The preset name is 1 to 32 of A-Z a-z 0-9 _ -.";
            if (!OnlineIni.ValidAddress(a)) return "The address is a host name or IP address, optionally :port (1 to 65535).";
            if (!OnlineIni.ValidName(n)) return "The online name is 3 to 16 of A-Z a-z 0-9 _ -, starting with a letter.";
            for (int i = 0; i < presets.Count; i++)
                if (i != except && string.Equals(presets[i].Label, l, StringComparison.OrdinalIgnoreCase)) return "A preset with that name exists.";
            return null;
        }

        void PresetMsg(string s) { onlineMsg.ForeColor = Color.FromArgb(170, 90, 0); onlineMsg.Text = s; }

        void PresetAdd()
        {
            string why = PresetFieldsProblem(-1);
            if (why == null && presets.Count >= OnlineIni.MaxPresets) why = "At most " + OnlineIni.MaxPresets + " presets.";
            if (why != null) { PresetMsg(why); return; }
            presets.Add(new Preset { Label = presetLabelBox.Text.Trim(), Address = presetAddrBox.Text.Trim(), Name = presetNameBox.Text.Trim() });
            RefreshPresetList();
            presetList.SelectedIndex = presets.Count - 1;
            OnlineChanged();
        }

        void PresetUpdate()
        {
            int i = presetList.SelectedIndex;
            if (i < 0 || i >= presets.Count) { PresetMsg("Pick a preset in the list first."); return; }
            string why = PresetFieldsProblem(i);
            if (why != null) { PresetMsg(why); return; }
            bool wasActive = string.Equals(presets[i].Label, activeLabel, StringComparison.OrdinalIgnoreCase);
            presets[i].Label = presetLabelBox.Text.Trim(); presets[i].Address = presetAddrBox.Text.Trim(); presets[i].Name = presetNameBox.Text.Trim();
            if (wasActive) activeLabel = presets[i].Label;
            RefreshPresetList();
            OnlineChanged();
        }

        void PresetDelete()
        {
            int i = presetList.SelectedIndex;
            if (i < 0 || i >= presets.Count) { PresetMsg("Pick a preset in the list first."); return; }
            if (string.Equals(presets[i].Label, activeLabel, StringComparison.OrdinalIgnoreCase)) activeLabel = "";
            presets.RemoveAt(i);
            presetList.SelectedIndex = -1;
            RefreshPresetList();
            OnlineChanged();
        }

        void PresetUse()
        {
            int i = presetList.SelectedIndex;
            if (i < 0 || i >= presets.Count) { PresetMsg("Pick a preset in the list first."); return; }
            activeLabel = presets[i].Label;
            RefreshPresetList();
            OnlineChanged();
        }

        // True when play_settings.txt turns rollback on, read the way jsp-launcher.exe (launcher.c load_env) and the
        // game do: a line is "JSP_ROLLBACK=" at column 0 (# and ; lines are comments; letter case is ignored, like
        // Windows environment names), the last such line wins, only trailing space, CR and LF are trimmed, and the
        // value is on when it is not empty and its first character is not '0'. Read only, never written; the file is
        // read at the time of the call because the in-game Port Settings page writes it.
        bool RollbackOn()
        {
            string v = "";
            try
            {
                if (!File.Exists(settingsFile)) return false;
                foreach (string line in File.ReadAllLines(settingsFile))
                    if (line.StartsWith("JSP_ROLLBACK=", StringComparison.OrdinalIgnoreCase)) v = line.Substring(13).TrimEnd(' ', '\r', '\n');
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return v.Length != 0 && v[0] != '0';
        }

        // The last "KEY=" line of play_settings.txt, read like RollbackOn (null when absent). Read only.
        string SettingsValue(string key)
        {
            string v = null;
            try
            {
                if (!File.Exists(settingsFile)) return null;
                foreach (string line in File.ReadAllLines(settingsFile))
                    if (line.StartsWith(key + "=", StringComparison.OrdinalIgnoreCase)) v = line.Substring(key.Length + 1).TrimEnd(' ', '\r', '\n');
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return v;
        }

        // A rollback role key is set (a start-up session of Port Settings > Online > Rollback: direct IP, VIA=repsn, or the bench). Rollback WITH a role
        // key and the game's own online cannot run together (the game refuses both); rollback without one is the Online Battle + rollback start.
        bool RollbackRoleKey()
        {
            foreach (string k in RollbackRoleKeys) { string v = SettingsValue(k); if (!string.IsNullOrEmpty(v)) return true; }
            return false;
        }

        // The lines of play_settings.txt this window does not own (otherLines, written back by SaveSettings): one key set, every older line of it dropped.
        void OtherSet(string key, string value)
        {
            otherLines.RemoveAll(l => l.StartsWith(key + "=", StringComparison.OrdinalIgnoreCase));
            if (value != null) otherLines.Add(key + "=" + value);
        }

        // One line in plain words: what the next start does online (the boxes as they are now, saved or not).
        void ShowOnlineState()
        {
            int m = OnlineMethod();
            if (m == 1 && rollbackBox.Checked)
            {
                onlineState.ForeColor = Color.FromArgb(0, 110, 40);
                // FIX (two-page Main Menu): Online Battle sits on its Battle Modes page; the fights are 2 vs 2 (3 vs 3 is offline Free Battle only)
                bool pages = menuBox == null || menuBox.Checked;
                onlineState.Text = "Online Battle + rollback (2 vs 2). In the game: Main Menu > " + (pages ? "Battle Modes > " : "") +
                    "Online Battle > Friendly Match; one player picks Create a Room, the other Search for a Room.";
            }
            else if (m == 1) { onlineState.ForeColor = SystemColors.ControlText; onlineState.Text = "Online Battle with the game's own netcode (rollback off)."; }
            else if (m == 2) { onlineState.ForeColor = SystemColors.ControlText; onlineState.Text = "Community server: no client in this port yet, the game stays offline."; }
            else
            {
                onlineState.ForeColor = SystemColors.GrayText;
                onlineState.Text = "Online play is off: no online service selected. To play Online Battle, " +
                    (serviceServer != null ? "click \"" + ServiceButtonText() + "\" below, or " : "") + "choose re-psn, enter a server and save.";
            }
        }

        // Reads both files into the controls. A file that cannot be used is reported and left alone.
        void LoadOnline()
        {
            bool was = loading; loading = true;
            string dir = OnlineIni.SharedDir(root);
            onlineWhere.Text = "Files: " + dir;
            OnlineIni ri, ci;
            string e1 = OnlineIni.Load(RepsnPath(), out ri), e2 = OnlineIni.Load(CommunityPath(), out ci);
            string note = e1 != null ? e1 : e2;
            bool on1 = ri.Get("repsn", "enabled") == "1", on2 = ci.Get("community", "enabled") == "1";
            if (on1 && on2) { note = "Both files were switched on; saving turns one off."; on1 = on2 = false; }
            bool roleKey = RollbackRoleKey();
            if ((on1 || on2) && RollbackOn() && roleKey)
            {
                string rn = "Rollback is on (Options > Port Settings > Online) and so is this method; the game refuses to start both. Turn one of them off.";
                note = note == null ? rn : note + " " + rn;
            }
            // first start (neither file exists): FIX (review): Off, no server; a suggested online name only. Nothing is written until the player
            // picks a method and a server and saves (a save while Off with no server writes neither file).
            onlineFresh = !ri.Exists && !ci.Exists && e1 == null && e2 == null;
            rbOnRepsn.Checked = on1; rbOnComm.Checked = on2; rbOnOff.Checked = !on1 && !on2;
            repsnServerBox.Text = ri.Get("repsn", "server") ?? "";
            repsnNameBox.Text = onlineFresh ? "Player" + new Random().Next(1000, 10000) : ri.Get("repsn", "name") ?? "";
            string rbv = SettingsValue("JSP_ROLLBACK"), relv = SettingsValue("JSP_ROLLBACK_RELAY");
            rollbackBox.Checked = onlineFresh ? (rbv == null && !roleKey) || (RollbackOn() && !roleKey) : (RollbackOn() && !roleKey);
            relayBox.Checked = relv == null || (relv.Length != 0 && relv[0] != '0');
            rollbackBox.Enabled = rbOnRepsn.Checked; relayBox.Enabled = rbOnRepsn.Checked && rollbackBox.Checked;
            ShowOnlineState();
            presets.Clear(); loadedLabels.Clear();
            foreach (string l in ci.PresetLabels())
            {
                string sec = OnlineIni.PresetSection(l);
                string a = ci.Get(sec, "address") ?? "", n = ci.Get(sec, "name") ?? "";
                if (!OnlineIni.ValidLabel(l) || presets.Count >= OnlineIni.MaxPresets) continue;
                presets.Add(new Preset { Label = l, Address = a, Name = n });
                loadedLabels.Add(l);
            }
            activeLabel = ci.Get("community", "active") ?? "";
            presetLabelBox.Text = presetAddrBox.Text = presetNameBox.Text = "";
            RefreshPresetList();
            repsnPanel.Enabled = true; commPanel.Enabled = rbOnComm.Checked;
            onlineDirty = false;
            onlineMsg.ForeColor = Color.FromArgb(170, 90, 0);
            onlineMsg.Text = note ?? "";
            if (onlineFresh)
                onlineMsg.Text = "No online service selected yet, so online is off. To play Online Battle: " +
                    (serviceServer != null ? "click \"" + ServiceButtonText() + "\" at the top of this tab, or " : "") +
                    "choose re-psn, enter a server (or Find on LAN), then Save online settings.";
            loading = was;
        }

        // Writes both files in one step: the one being switched off first, then the one switched on, so that never
        // both say enabled=1 on disk. Both files are read again just before; only the keys owned here change.
        // Returns null when saved, else the reason.
        string SaveOnline()
        {
            int m = OnlineMethod();
            string server = repsnServerBox.Text.Trim(), rname = repsnNameBox.Text.Trim();
            if (m == 1)
            {
                if (!OnlineIni.ValidAddress(server)) return "re-psn: the server is a host name or IP address, optionally :port (1 to 65535).";
                if (!OnlineIni.ValidName(rname)) return "re-psn: the online name is 3 to 16 of A-Z a-z 0-9 _ -, starting with a letter.";
            }
            // ENHANCEMENT (Online Battle + rollback): only rollback WITH a role key conflicts with an online method; re-psn with the box ticked removes the role keys.
            if (m == 2 && RollbackOn() && RollbackRoleKey())
                return "Rollback is on (Port Settings > Online). Turn it off there first, or keep this tab on Off: only one online method can be active.";
            Preset act = null;
            foreach (Preset q in presets) if (string.Equals(q.Label, activeLabel, StringComparison.OrdinalIgnoreCase)) act = q;
            if (m == 2 && act == null) return "Community server: pick a preset and press \"Use this one\" (add one first if the list is empty).";

            OnlineIni ri, ci;
            string e = OnlineIni.Load(RepsnPath(), out ri);
            if (e != null) return e;
            e = OnlineIni.Load(CommunityPath(), out ci);
            if (e != null) return e;

            bool writeR = ri.Exists || m == 1 || (OnlineIni.ValidAddress(server) && OnlineIni.ValidName(rname)), writeC = ci.Exists || m == 2 || presets.Count > 0;
            if (writeR)
            {
                ri.SetPreamble("; re-psn server settings. Written by the launcher; the game reads it.");
                ri.Set("repsn", "enabled", m == 1 ? "1" : "0");
                if (m == 1 || (OnlineIni.ValidAddress(server) && OnlineIni.ValidName(rname)))
                { ri.Set("repsn", "server", server); ri.Set("repsn", "name", rname); }
            }
            if (writeC)
            {
                ci.SetPreamble("; Community server settings. Features that exist only in this port do not work on a community server.");
                ci.Set("community", "enabled", m == 2 ? "1" : "0");
                ci.Set("community", "active", act != null ? act.Label : "");
                foreach (string old in loadedLabels)
                {
                    bool kept = false;
                    foreach (Preset q in presets) if (string.Equals(q.Label, old, StringComparison.OrdinalIgnoreCase)) kept = true;
                    if (!kept) ci.RemovePreset(old);
                }
                foreach (Preset q in presets)
                {
                    ci.Set(OnlineIni.PresetSection(q.Label), "address", q.Address);
                    ci.Set(OnlineIni.PresetSection(q.Label), "name", q.Name);
                }
            }
            // the side being switched off goes to disk first
            string err = null;
            if (m == 1) { if (writeC) err = ci.Save(); if (err == null && writeR) err = ri.Save(); }
            else { if (writeR) err = ri.Save(); if (err == null && writeC) err = ci.Save(); }
            if (err != null) { onlineMsg.ForeColor = Color.Firebrick; onlineMsg.Text = err; return err; }
            // the rollback lines of play_settings.txt (written with the rest by SaveSettings). re-psn: the box decides; ticked = the lobby start, so the role keys
            // of Port Settings > Online > Rollback go (as the in-game page does). Off or Community: a lobby rollback line is turned off (nothing to pair with
            // offline); a role-key rollback (the direct-IP method) is left alone.
            if (m == 1)
            {
                OtherSet("JSP_ROLLBACK", rollbackBox.Checked ? "1" : "0");
                if (rollbackBox.Checked)
                {
                    OtherSet("JSP_ROLLBACK_RELAY", relayBox.Checked ? "1" : "0");
                    foreach (string k in RollbackRoleKeys) OtherSet(k, null);
                    OtherSet("JSP_ROLLBACK_ROLE", null);
                }
                SaveSettings();
            }
            else if (RollbackOn() && !RollbackRoleKey()) { OtherSet("JSP_ROLLBACK", "0"); SaveSettings(); }
            LoadOnline();
            onlineMsg.ForeColor = SystemColors.GrayText;
            onlineMsg.Text = m == 0 ? "Saved. Online is off." : m == 1 ? (rollbackBox.Checked ? "Saved. Online is on, with rollback for Online Battle." : "Saved. Online is on (the game's own netcode).") : "Saved. The community server is on.";
            return null;
        }

        // =====================================================================
        // Settings file (jstars\play_settings.txt, KEY=VALUE lines; play.ps1
        // turns every line into an environment variable for the game)
        // =====================================================================

        void LoadSettings()
        {
            var cur = new Dictionary<string, string>();
            if (File.Exists(settingsFile))
            {
                foreach (string line in File.ReadAllLines(settingsFile))
                {
                    string t = line.Trim();
                    int eq = t.IndexOf('=');
                    if (t.Length == 0 || t.StartsWith("#") || eq <= 0) continue;
                    string k = t.Substring(0, eq).Trim(), v = t.Substring(eq + 1).Trim();
                    if (k == "RES_SCALE" || k == "FULLSCREEN" || k == "WINDOW_SIZE" || k == "BOOST_OFF_ON_EXIT" || k == "UI_SCALE" || k == "AA_MODE" || k == "FX_FULL" || k == "TITLE_STATS" || k == "FPS_COUNTER" || k == "ANISO" || k == "SHARPEN" || k == "PIPE" || k == "PIPE_SEEN" || k == "MENU_PAGES" || k == "MODEL_PREVIEW" || k == "HD_TEXTURES" ||
                        k == "SHADOW_SCALE" || k == "SHADOW_RANGE" || k == "MODEL_DETAIL" || k == "OBJECT_DISTANCE" ||
                        k == "INPUT_MODE" || k == "MOUSE_SENS" || k.StartsWith("PAD_KEY_") || k.StartsWith("KB_KEY_") ||
                        k.StartsWith("KBM_KEY_") || k.StartsWith("PAD_BTN_"))
                        cur[k] = v;
                    else
                        if (k != "JSP_UNLOCK_ALL") otherLines.Add(k + "=" + v);   // kept as they are; the cheat is never taken from the file
                }
            }
            int scale; string s;
            // First launch (no RES_SCALE line: the player never chose): the scale for this screen (AutoRes); a saved choice is kept.
            if (!cur.ContainsKey("RES_SCALE")) { scale = AutoRes.Pick(out autoResNote); AutoRes.MarkAuto(otherLines); }
            else if (!cur.TryGetValue("RES_SCALE", out s) || !int.TryParse(s, out scale)) scale = 1;
            resBox.SelectedIndex = Math.Max(1, Math.Min(4, scale)) - 1;
            bool full = cur.TryGetValue("FULLSCREEN", out s) && s == "1";
            rbFull.Checked = full; rbWindow.Checked = !full;
            winBox.Enabled = !full;
            winBox.SelectedIndex = 0;
            if (cur.TryGetValue("WINDOW_SIZE", out s))
            {
                string want = s.Replace("x", " x ");
                int idx = winBox.Items.IndexOf(want);
                if (idx < 0) idx = winBox.Items.Add(want);
                winBox.SelectedIndex = idx;
            }
            boostOffBox.Checked = !(cur.TryGetValue("BOOST_OFF_ON_EXIT", out s) && s == "0");
            double ui;
            if (cur.TryGetValue("UI_SCALE", out s) && double.TryParse(s, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out ui))
                hudBar.Value = Math.Max(10, Math.Min(20, (int)Math.Round(ui * 20)));
            int aa = cur.TryGetValue("AA_MODE", out s) ? Array.IndexOf(AaIds, s.ToLowerInvariant()) : 1;
            aaBox.SelectedIndex = aa < 0 ? 1 : aa;
            fxFullBox.Checked = !(cur.TryGetValue("FX_FULL", out s) && s == "0");
            statsBox.Checked = cur.TryGetValue("TITLE_STATS", out s) ? s == "1" : !installed;
            fpsBox.Checked = cur.TryGetValue("FPS_COUNTER", out s) && s == "1";
            int an = cur.TryGetValue("ANISO", out s) ? Array.IndexOf(AnisoIds, s.Trim()) : 4;
            anisoBox.SelectedIndex = an < 0 ? 4 : an;
            int shp = 2;   // SHARPEN: the nearest step to a hand-written value
            if (cur.TryGetValue("SHARPEN", out s)) { int v; if (int.TryParse(s.Trim(), out v)) shp = Math.Max(0, Math.Min(4, (v + 12) / 25)); }
            sharpBox.SelectedIndex = shp;
            hdTexBox.Checked = !(cur.TryGetValue("HD_TEXTURES", out s) && s.Trim() == "0");   // on unless the file says 0 (the game's rule)
            // Two-thread drawing is on by default (toolkit patch 7907). A file written before that has PIPE=0 for everyone who never touched the box:
            // PIPE counts only when the same file carries PIPE_SEEN=2 (written by this window from now on), otherwise the box shows the default (on).
            pipeBox.Checked = !(cur.TryGetValue("PIPE_SEEN", out s) && s == "2" && cur.TryGetValue("PIPE", out s) && s != "1");
            // The two-page Main Menu is on unless the file says MENU_PAGES=0 (the same rule the game uses).
            menuBox.Checked = !(cur.TryGetValue("MENU_PAGES", out s) && s == "0");
            // The Model Viewer is off unless the file says MODEL_PREVIEW=1 (the same rule the game uses).
            viewerBox.Checked = cur.TryGetValue("MODEL_PREVIEW", out s) && s.Trim() == "1";
            // Graphics tab: an unknown or missing value shows the default (Medium, Normal, Normal, Normal).
            int sh;
            if (!cur.TryGetValue("SHADOW_SCALE", out s) || !int.TryParse(s, out sh)) sh = 2;
            shadowBox.SelectedIndex = Math.Max(1, Math.Min(4, sh)) - 1;
            shadowRangeBox.SelectedIndex = cur.TryGetValue("SHADOW_RANGE", out s) && s.Trim() == "2" ? 1 : 0;
            int mdi = cur.TryGetValue("MODEL_DETAIL", out s) ? Array.IndexOf(ModelDetailIds, s.Trim()) : 0;
            modelDetailBox.SelectedIndex = mdi < 0 ? 0 : mdi;
            int odi = cur.TryGetValue("OBJECT_DISTANCE", out s) ? Array.IndexOf(ObjectDistIds, s.Trim()) : 1;
            objectDistBox.SelectedIndex = odi < 0 ? 1 : odi;
            // Keyboard page: KB_KEY_*, or PAD_KEY_* from before the input types existed.
            // Keyboard & Mouse page: KBM_KEY_*, else a copy of the keyboard page.
            string kbPrefix = HasPrefix(cur, "KB_KEY_") ? "KB_KEY_" : "PAD_KEY_";
            LoadKeys(cur, kbActions, kbPrefix);
            LoadKeys(cur, kbmActions, HasPrefix(cur, "KBM_KEY_") ? "KBM_KEY_" : kbPrefix);
            foreach (PadButton b in padButtons)
                if (cur.TryGetValue("PAD_BTN_" + b.Id, out s) && Array.IndexOf(XButtons, s.ToUpperInvariant()) >= 0) b.Value = s.ToUpperInvariant();
            double sens;
            if (cur.TryGetValue("MOUSE_SENS", out s) && double.TryParse(s, System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out sens))
                sensBar.Value = Math.Max(1, Math.Min(20, (int)Math.Round(sens * 4)));
            int mode = Array.IndexOf(ModeIds, cur.TryGetValue("INPUT_MODE", out s) ? s.ToLowerInvariant() : "keyboard");
            modeBox.SelectedIndex = mode < 0 ? 0 : mode;
        }

        static bool HasPrefix(Dictionary<string, string> cur, string prefix)
        {
            foreach (string k in cur.Keys) if (k.StartsWith(prefix)) return true;
            return false;
        }

        static void LoadKeys(Dictionary<string, string> cur, List<PadAction> set, string prefix)
        {
            string s;
            foreach (PadAction a in set)
            {
                if (!cur.TryGetValue(prefix + a.Id, out s)) continue;
                int vk;
                if (s.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? int.TryParse(s.Substring(2), System.Globalization.NumberStyles.HexNumber, null, out vk) : int.TryParse(s, out vk))
                    if (vk > 0 && vk < 256) a.Vk = vk;
            }
        }

        // The pack's status as jsp-launcher.exe --hdtex-status prints it (the same check the game makes), shown under the box.
        void RefreshHdTexStatus()
        {
            if (hdTexStatus == null || !installed || launcherExe == null || !File.Exists(launcherExe)) return;
            if (!hdTexBox.Checked) { hdTexStatus.Text = "Off: the game uses the original textures."; hdTexLink.Visible = false; return; }
            hdTexStatus.Text = "Checking the HD texture pack...";
            string exePath = launcherExe, dir = root;
            new Thread(delegate () {
                string line = "";
                try
                {
                    var psi = new ProcessStartInfo(exePath, "--hdtex-status") { UseShellExecute = false, CreateNoWindow = true,
                                                                               RedirectStandardOutput = true, WorkingDirectory = dir };
                    using (Process pr = Process.Start(psi))
                    {
                        var outTask = pr.StandardOutput.ReadToEndAsync();   // read while waiting, so the 30 s limit really applies
                        if (!pr.WaitForExit(30000)) { try { pr.Kill(); } catch (Exception) { } line = "HD textures: the status check took over 30 s"; }
                        else line = outTask.Wait(5000) ? outTask.Result.Trim() : "";
                    }
                }
                catch (Exception) { line = ""; }
                string text = HdTexText(line);
                bool offer = line.StartsWith("HD textures: not installed");
                try { BeginInvoke((MethodInvoker)delegate { hdTexStatus.Text = text; hdTexLink.Visible = offer; }); } catch (Exception) { }
            }) { IsBackground = true }.Start();
        }
        static string HdTexText(string line)
        {
            if (line.StartsWith("HD textures: on ")) return "Pack installed " + line.Substring("HD textures: on ".Length);
            if (line.StartsWith("HD textures: not installed")) return "Not installed. The pack goes in the hdtex folder of the install folder.";
            if (line.StartsWith("HD textures: disc not matched")) return "Disc not matched: your disc folder is not a supported J-Stars disc, so the original textures are used.";
            if (line.StartsWith("HD textures: ")) return line.Substring("HD textures: ".Length);
            return "The status could not be read (jsp-launcher.exe --hdtex-status).";
        }

        void SaveIfReady() { if (!loading) SaveSettings(); }

        void SaveSettings()
        {
            var lines = new List<string>();
            lines.Add("# Written by the J-Stars launcher (also read by Play J-Stars.bat).");
            lines.Add("RES_SCALE=" + (resBox.SelectedIndex + 1));
            lines.Add("FULLSCREEN=" + (rbFull.Checked ? "1" : "0"));
            if (winBox.SelectedIndex > 0) lines.Add("WINDOW_SIZE=" + ((string)winBox.SelectedItem).Replace(" ", ""));
            if (!installed) lines.Add("BOOST_OFF_ON_EXIT=" + (boostOffBox.Checked ? "1" : "0"));
            lines.Add("UI_SCALE=" + (hudBar.Value / 20.0).ToString("0.00", System.Globalization.CultureInfo.InvariantCulture));
            lines.Add("AA_MODE=" + AaIds[aaBox.SelectedIndex]);
            lines.Add("FX_FULL=" + (fxFullBox.Checked ? "1" : "0"));
            lines.Add("TITLE_STATS=" + (statsBox.Checked ? "1" : "0"));
            lines.Add("FPS_COUNTER=" + (fpsBox.Checked ? "1" : "0"));
            lines.Add("ANISO=" + AnisoIds[anisoBox.SelectedIndex]);
            lines.Add("SHARPEN=" + SharpIds[sharpBox.SelectedIndex]);
            lines.Add("PIPE_SEEN=2");   // marks PIPE below as a choice made with the on-by-default window
            lines.Add("PIPE=" + (pipeBox.Checked ? "1" : "0"));
            if (!menuBox.Checked) lines.Add("MENU_PAGES=0");   // on is the default: nothing is written for it
            if (!hdTexBox.Checked) lines.Add("HD_TEXTURES=0");   // on is the default: nothing is written for it
            lines.Add("MODEL_PREVIEW=" + (viewerBox.Checked ? "1" : "0"));
            lines.Add("SHADOW_SCALE=" + (shadowBox.SelectedIndex + 1));
            lines.Add("SHADOW_RANGE=" + (shadowRangeBox.SelectedIndex == 1 ? "2" : "1"));
            lines.Add("MODEL_DETAIL=" + ModelDetailIds[modelDetailBox.SelectedIndex]);
            lines.Add("OBJECT_DISTANCE=" + ObjectDistIds[objectDistBox.SelectedIndex]);
            lines.Add("INPUT_MODE=" + ModeIds[Mode]);
            lines.Add("# Keys the game uses: the active page's keys as Windows virtual-key codes (0x01-0x06 = mouse buttons).");
            foreach (PadAction a in CurrentKeys())
                lines.Add("PAD_KEY_" + a.Id + "=0x" + a.Vk.ToString("X2"));
            lines.Add("MOUSE_SENS=" + mouseSens.ToString("0.00", System.Globalization.CultureInfo.InvariantCulture));
            lines.Add("# Controller: the Xbox-style button that presses each PS3 button.");
            foreach (PadButton b in padButtons)
                lines.Add("PAD_BTN_" + b.Id + "=" + b.Value);
            lines.Add("# Launcher only: the saved Keyboard and Keyboard & Mouse pages.");
            foreach (PadAction a in kbActions)
                lines.Add("KB_KEY_" + a.Id + "=0x" + a.Vk.ToString("X2"));
            foreach (PadAction a in kbmActions)
                lines.Add("KBM_KEY_" + a.Id + "=0x" + a.Vk.ToString("X2"));
            lines.AddRange(otherLines);
            try { File.WriteAllLines(settingsFile, lines.ToArray(), Encoding.ASCII); }
            catch (Exception ex) { statusLabel.Text = "Could not save settings: " + ex.Message; }
        }

        // =====================================================================
        // Starting and stopping the game
        // =====================================================================

        StreamWriter log;
        void Log(string s)
        {
            try { if (log != null) { log.WriteLine(DateTime.Now.ToString("HH:mm:ss") + "  " + s); log.Flush(); } } catch { }
        }

        volatile string lastStatus = "";
        void Status(string s)
        {
            lastStatus = s;
            if (InvokeRequired) { try { BeginInvoke((MethodInvoker)delegate { statusLabel.Text = s; }); } catch { } }
            else statusLabel.Text = s;
            Log(s);
        }

        // Unsaved Online tab edits are saved with the rest, or the start waits (shows the Online tab and the reason).
        bool SaveOnlineIfDirty()
        {
            if (!onlineDirty) return true;
            string oerr = SaveOnline();
            if (oerr == null) return true;
            tabs.SelectedIndex = tabs.TabPages.Count - 1;
            MessageBox.Show(this, oerr, Text);
            return false;
        }

        void StartGame()
        {
            if (gameRunning) return;
            if (installed)   // jsp-launcher.exe does the rest (disc check, paths.txt, these settings, boost)
            {
                if (!File.Exists(exe)) { MessageBox.Show(this, "The game is not built yet. Run \"Build again\" from the Start menu.", Text); return; }
                if (Process.GetProcessesByName(gameProc).Length > 0) { MessageBox.Show(this, "The game is already running.", Text); return; }
                if (!SaveOnlineIfDirty()) return;
                SaveSettings();
                unlockThisRun = false;
                if (unlockBox.Checked)
                {
                    string why = BackupSave();
                    if (why != null) { Status("Not started: no save backup."); MessageBox.Show(this, why + "\n\nThe game was not started.", Text); return; }
                    unlockThisRun = true;
                    unlockBox.Checked = false;   // one start only: the unlocks are written into the save and cannot be undone
                    Status("Save backed up. Unlock everything is on for this start only.");
                }
                var lpsi = new ProcessStartInfo(launcherExe) { WorkingDirectory = root, UseShellExecute = false };
                lpsi.EnvironmentVariables.Remove("JSP_UNLOCK_ALL");   // only the Cheats box, after its backup
                if (unlockThisRun) lpsi.EnvironmentVariables["JSP_UNLOCK_ALL"] = "1";   // jsp-launcher.exe passes its environment on to the game
                try { Process.Start(lpsi); }
                catch (Exception ex) { MessageBox.Show(this, "Could not start the game:\n" + ex.Message, Text); return; }
                Close();
                return;
            }
            if (!File.Exists(exe)) { MessageBox.Show(this, "The game is not built yet:\n" + exe, Text); return; }
            if (!File.Exists(iso)) { MessageBox.Show(this, "The game disc image was not found:\n" + iso, Text); return; }
            if (Process.GetProcessesByName(gameProc).Length > 0) { MessageBox.Show(this, "The game is already running.", Text); return; }
            if (!SaveOnlineIfDirty()) return;
            SaveSettings();
            unlockThisRun = false;
            if (unlockBox.Checked)
            {
                string why = BackupSave();
                if (why != null) { Status("Not started: no save backup."); MessageBox.Show(this, why + "\n\nThe game was not started.", Text); return; }
                unlockThisRun = true;
                unlockBox.Checked = false;   // one start only: the unlocks are written into the save and cannot be undone
                Status("Save backed up. Unlock everything is on for this start only.");
            }
            gameRunning = true;
            startBtn.Enabled = false;
            var t = new Thread(RunGame); t.IsBackground = false; t.Start();
        }

        // Background thread: mount, boost, run, wait, boost off, unmount.
        void RunGame()
        {
            Directory.CreateDirectory(runDir);
            Directory.CreateDirectory(Path.Combine(here, "hdd0"));
            try { log = new StreamWriter(Path.Combine(runDir, "launcher_log.txt"), false); } catch { log = null; }
            Log("Launcher start. Settings: " + string.Join(" | ", File.ReadAllLines(settingsFile)));
            if (unlockThisRun) Log(backupNote);

            bool mountedHere = false, boostOff = true;
            Process boostOn = null;
            try
            {
                boostOn = RunBat(Path.Combine(boostDir, "boost_on.bat"), false);
                Log(boostOn != null ? "CPU boost on requested." : "boost_on.bat not found, boost left as it is.");

                Status("Mounting the game disc...");
                string drive = null, outp = null;
                for (int attempt = 1; attempt <= 2; attempt++)
                {
                    // Right after a previous run unmounted the disc, the first mount can fail: retry once.
                    if (attempt == 2) { Status("Disc not ready, trying again..."); Thread.Sleep(2000); }
                    outp = RunPowerShell(
                        "$ErrorActionPreference='Stop'; $iso='" + iso.Replace("'", "''") + "'; " +
                        "$img=Get-DiskImage -ImagePath $iso; $here=$false; " +
                        "if (-not $img.Attached) { $img=Mount-DiskImage -ImagePath $iso -Access ReadOnly -PassThru; $here=$true }; " +
                        "'DRIVE=' + ($img | Get-Volume).DriveLetter; 'MOUNTED_HERE=' + $here");
                    foreach (string line in outp.Split('\n'))
                    {
                        string l = line.Trim();
                        if (l.StartsWith("DRIVE=")) drive = l.Substring(6);
                        if (l == "MOUNTED_HERE=True") mountedHere = true;
                    }
                    Log("Mount attempt " + attempt + ": " + outp.Trim().Replace("\r\n", " | "));
                    if (!string.IsNullOrEmpty(drive) && drive.Length == 1) break;
                    drive = null;
                }
                if (drive == null) throw new Exception("Could not mount the disc image.\n" + outp.Trim());

                if (boostOn != null) boostOn.WaitForExit(15000);

                var psi = new ProcessStartInfo(exe, "\"" + elf + "\"");
                psi.WorkingDirectory = runDir;
                psi.UseShellExecute = false;
                psi.CreateNoWindow = true;
                psi.RedirectStandardOutput = true;
                psi.RedirectStandardError = true;
                psi.EnvironmentVariables["PS3_VFS_ROOT"] = drive + ":/";
                psi.EnvironmentVariables["PS3_HDD0_ROOT"] = Path.Combine(here, "hdd0").Replace('\\', '/');
                psi.EnvironmentVariables["PS3_DEV_FLASH"] = Path.Combine(root, @"RPCS3\dev_flash").Replace('\\', '/');
                psi.EnvironmentVariables["PS3_TITLE"] = "J-Stars Victory VS+";
                psi.EnvironmentVariables["PS3_VERBOSE"] = "0";
                foreach (string line in File.ReadAllLines(settingsFile))   // same rule as play.ps1
                {
                    string t = line;
                    int hash = t.IndexOf('#'); if (hash >= 0) t = t.Substring(0, hash);
                    int eq = t.IndexOf('='); if (eq <= 0) continue;
                    string k = t.Substring(0, eq).Trim(), v = t.Substring(eq + 1).Trim();
                    if (k.Length > 0) psi.EnvironmentVariables[k] = v;
                }
                boostOff = psi.EnvironmentVariables["BOOST_OFF_ON_EXIT"] != "0";
                psi.EnvironmentVariables.Remove("JSP_UNLOCK_ALL");   // never from the settings file: only the Cheats box, after its backup
                if (unlockThisRun) { psi.EnvironmentVariables["JSP_UNLOCK_ALL"] = "1"; Log("Unlock everything: on for this start (save backed up)."); }

                psi.EnvironmentVariables["JSP_SETTINGS_FILE"] = settingsFile;   // the in-game settings pages write this file (jsp_settings.cpp)

                Status("Starting the game...");
                game = Process.Start(psi);
                Thread o = Pump(game.StandardOutput.BaseStream, KeepPrevious(Path.Combine(runDir, "play_stdout.txt")));   // FIX (test13): stdout's [psnr] lines too
                Thread e = Pump(game.StandardError.BaseStream, KeepPrevious(Path.Combine(runDir, "play_stderr.txt")));
                Status("Game running (disc on " + drive + ":). Close the game window or press Exit to stop.");
                // Once the game's window is up the launcher hides; this thread stays to
                // clean up (boost off, unmount) and then ends the launcher.
                for (int i = 0; i < 360 && !game.HasExited; i++)
                {
                    if (GameHasWindow(game.Id))
                    {
                        hiddenForGame = true;
                        Log("Game window is up, launcher hidden.");
                        BeginInvoke((MethodInvoker)delegate { Hide(); });
                        break;
                    }
                    Thread.Sleep(250);
                }
                game.WaitForExit();
                o.Join(3000); e.Join(3000);
                Log("Game exited with code " + game.ExitCode + ".");
            }
            catch (Exception ex)
            {
                Status("Could not start: " + ex.Message.Split('\n')[0]);
                Log(ex.ToString());
                try { BeginInvoke((MethodInvoker)delegate { MessageBox.Show(this, ex.Message, Text); }); } catch { }
            }
            finally
            {
                if (boostOff)
                {
                    Process p = RunBat(Path.Combine(boostDir, "boost_off.bat"), true);
                    Log(p != null ? "CPU boost off." : "boost_off.bat not found.");
                }
                else Log("CPU boost left on (option unticked).");
                if (mountedHere)
                {
                    RunPowerShell("Dismount-DiskImage -ImagePath '" + iso.Replace("'", "''") + "' | Out-Null");
                    Log("Disc unmounted.");
                }
                int code = 0; try { code = game != null ? game.ExitCode : 0; } catch { }
                game = null;
                gameRunning = false;
                if (lastStatus.StartsWith("Game running") || lastStatus.StartsWith("Closing"))
                    Status("Game closed" + (code != 0 ? " (exit code " + code + ", see jstars\\run\\play_stderr.txt)." : "."));
                try { if (log != null) log.Close(); } catch { }
                log = null;
                try {
                    BeginInvoke((MethodInvoker)delegate {
                        startBtn.Enabled = true;
                        if (closingAfterGame || hiddenForGame) { Close(); return; }   // nothing left running
                        if (WindowState == FormWindowState.Minimized) WindowState = FormWindowState.Normal;
                        Activate();
                    });
                } catch { }
            }
        }

        // ENHANCEMENT: the previous launch's log becomes NAME.prev.txt (one kept) before this launch rewrites NAME.txt, so a relaunch after a
        // freeze or a failed online match keeps the evidence; the support bundle takes both (installer/tools/support_bundle.py). Returns file.
        static string KeepPrevious(string file)
        {
            try
            {
                if (File.Exists(file))
                {
                    string prev = Path.Combine(Path.GetDirectoryName(file), Path.GetFileNameWithoutExtension(file) + ".prev" + Path.GetExtension(file));
                    if (File.Exists(prev)) File.Delete(prev);
                    File.Move(file, prev);
                }
            }
            catch { }   // a locked or read-only file: this launch still writes NAME.txt (FileMode.Create), only the copy is lost
            return file;
        }

        static Thread Pump(Stream from, string file)
        {
            var t = new Thread(delegate () {
                try { using (var f = new FileStream(file, FileMode.Create, FileAccess.Write, FileShare.Read)) {
                    var buf = new byte[65536]; int n;
                    while ((n = from.Read(buf, 0, buf.Length)) > 0) { f.Write(buf, 0, n); f.Flush(); }
                } } catch { }
            });
            t.IsBackground = true; t.Start();
            return t;
        }

        // Run a .bat with no console window; null when the file is missing.
        static Process RunBat(string bat, bool wait)
        {
            if (!File.Exists(bat)) return null;
            var psi = new ProcessStartInfo("cmd.exe", "/c \"\"" + bat + "\"\"") { UseShellExecute = false, CreateNoWindow = true };
            Process p = Process.Start(psi);
            if (wait) p.WaitForExit(15000);
            return p;
        }

        // A plain -Command (no -EncodedCommand: security software flags hidden encoded
        // PowerShell). Progress is silenced, or it lands on stderr as a CLIXML blob.
        static string RunPowerShell(string script)
        {
            script = "$ProgressPreference='SilentlyContinue'; " + script;
            var psi = new ProcessStartInfo("powershell.exe", "-NoProfile -NonInteractive -Command \"" + script.Replace("\"", "\\\"") + "\"") {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            using (Process p = Process.Start(psi))
            {
                var err = p.StandardError.ReadToEndAsync();
                string o = p.StandardOutput.ReadToEnd();
                p.WaitForExit(60000);
                return o + err.Result;
            }
        }

        // ---- closing the game gently ----
        delegate bool EnumWindowsProc(IntPtr h, IntPtr l);
        [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc cb, IntPtr l);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
        const uint WM_CLOSE = 0x0010;

        volatile bool hiddenForGame;

        static bool GameHasWindow(int pid)
        {
            bool found = false;
            EnumWindows(delegate (IntPtr h, IntPtr l) {
                uint p; GetWindowThreadProcessId(h, out p);
                if (p == (uint)pid && IsWindowVisible(h)) { found = true; return false; }
                return true;
            }, IntPtr.Zero);
            return found;
        }

        // Post WM_CLOSE to the game's visible windows: the same as clicking the X.
        static int CloseGameWindows(int pid)
        {
            int n = 0;
            EnumWindows(delegate (IntPtr h, IntPtr l) {
                uint p; GetWindowThreadProcessId(h, out p);
                if (p == (uint)pid && IsWindowVisible(h)) { PostMessage(h, WM_CLOSE, IntPtr.Zero, IntPtr.Zero); n++; }
                return true;
            }, IntPtr.Zero);
            return n;
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            Process g = game;
            if (gameRunning && g != null)
            {
                e.Cancel = true;
                if (closingAfterGame) return;
                if (MessageBox.Show(this, "The game is still running. Close the game and exit?", Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
                    return;
                closingAfterGame = true;
                exitBtn.Enabled = false;
                Status("Closing the game...");
                int pid = g.Id;
                var t = new Thread(delegate () {
                    if (CloseGameWindows(pid) == 0) { try { g.CloseMainWindow(); } catch { } }
                    if (g.WaitForExit(20000)) return;
                    bool force = false;
                    Invoke((MethodInvoker)delegate {
                        force = MessageBox.Show(this, "The game did not close within 20 seconds. Force it to stop?", Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning) == DialogResult.Yes;
                        if (!force) { closingAfterGame = false; exitBtn.Enabled = true; Status("Game still running."); }
                    });
                    if (force) { Log("Forced stop."); try { g.Kill(); } catch { } }
                });
                t.IsBackground = true; t.Start();
                return;
            }
            if (gameRunning) { e.Cancel = true; Status("Still starting the game; press Exit again in a moment."); return; }
            base.OnFormClosing(e);
        }

        // ---- display modes ----
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct DEVMODE
        {
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
            public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
            public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
            public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
            public short dmLogPixels;
            public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
            public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
        }
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern bool EnumDisplaySettings(string device, int mode, ref DEVMODE dm);
    }

    // ---- AutoRes: the first-launch internal resolution (graphics lane 2). The same text in JStarsLauncher.cs and JStarsLauncher19.cs
    // (installer/tools/autores_test.py checks it, and that firstrun.py's AUTORES_* tables hold the same numbers).
    // Used only when the settings file has no RES_SCALE line (a player who never chose): a chosen value is never replaced.
    // RES_SCALE n renders at n x 1280x720 and the swap chain is stretched to the window (docs/notes/RESOLUTION.md), so a scale whose
    // size is at or above the screen is real detail (1440p on a 1080p screen is 2x supersampling). Rule: the primary screen's current
    // mode, as a 16:9 height (the shorter of the height and width x 9/16, so ultrawide and 16:10 count by their 16:9 part): at least
    // 2000 -> 3 (4K and up), at least 1000 -> 2 (1080p to 1600p), else 1. Cap for weak GPUs: the largest dedicated video memory any
    // display adapter reports (registry HardwareInformation.qwMemorySize / MemorySize): under 1536 MB -> 1 (integrated GPUs),
    // under 3584 MB -> 2; not readable -> 2. 4 is never picked (heavy; a player can still choose it).
    static class AutoRes
    {
        static readonly int[,] Steps = { { 2000, 3 }, { 1000, 2 } };        // (16:9 height at least, RES_SCALE), else 1
        static readonly int[,] VramCaps = { { 1536, 1 }, { 3584, 2 } };     // (dedicated video memory under MB, highest RES_SCALE)
        const int UnknownCap = 2;                                         // video memory not readable

        public static int ForScreen(int w, int h, long vramMB)
        {
            if (w < h) { int t = w; w = h; h = t; }
            int eff = Math.Min(h, w * 9 / 16), scale = 1;
            for (int i = 0; i < Steps.GetLength(0); i++)
                if (eff >= Steps[i, 0]) { scale = Steps[i, 1]; break; }
            int cap = UnknownCap;
            if (vramMB > 0)
            {
                cap = 4;
                for (int i = 0; i < VramCaps.GetLength(0); i++)
                    if (vramMB < VramCaps[i, 0]) { cap = VramCaps[i, 1]; break; }
            }
            return Math.Max(1, Math.Min(scale, cap));
        }

        // The largest dedicated video memory of the display adapters, in MB; 0 = not readable.
        public static long DedicatedVramMB()
        {
            long best = 0;
            try
            {
                using (var cls = Microsoft.Win32.Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}"))
                {
                    if (cls == null) return 0;
                    foreach (string sub in cls.GetSubKeyNames())
                    {
                        if (sub.Length != 4) continue;
                        try
                        {
                            using (var k = cls.OpenSubKey(sub))
                            {
                                if (k == null) continue;
                                long bytes = 0;
                                object q = k.GetValue("HardwareInformation.qwMemorySize"), d = k.GetValue("HardwareInformation.MemorySize");
                                if (q is long) bytes = (long)q;
                                else if (d is int) bytes = (uint)(int)d;
                                else if (d is byte[] && ((byte[])d).Length >= 4) bytes = BitConverter.ToUInt32((byte[])d, 0);
                                if ((bytes >> 20) > best) best = bytes >> 20;
                            }
                        }
                        catch { }
                    }
                }
            }
            catch { }
            return best;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct DevMode
        {
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
            public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
            public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
            public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
            public short dmLogPixels;
            public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
            public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
        }
        [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "EnumDisplaySettingsW")]
        static extern bool EnumDisplaySettingsW(string device, int mode, ref DevMode dm);

        // The primary screen's current mode in real pixels (ENUM_CURRENT_SETTINGS: not scaled by the Windows DPI setting).
        public static Size PrimaryScreen()
        {
            var dm = new DevMode(); dm.dmSize = (short)Marshal.SizeOf(typeof(DevMode));
            if (EnumDisplaySettingsW(null, -1, ref dm) && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0) return new Size(dm.dmPelsWidth, dm.dmPelsHeight);
            try { return Screen.PrimaryScreen.Bounds.Size; } catch { return new Size(1280, 720); }
        }

        // RES_SCALE_AUTO=1 beside an automatic RES_SCALE arms the game's safe mode (installer/port/jsp/jsp_safemode.h): under 27 FPS for
        // 10 fight seconds, the next start is one step lower. A choice in this window drops both marks (PlayerChose).
        public static void MarkAuto(List<string> other)
        {
            other.RemoveAll(l => l.StartsWith("RES_SCALE_AUTO=", StringComparison.OrdinalIgnoreCase));
            other.Add("RES_SCALE_AUTO=1");
        }
        public static void PlayerChose(List<string> other)
        {
            other.RemoveAll(l => l.StartsWith("RES_SCALE_AUTO=", StringComparison.OrdinalIgnoreCase) || l.StartsWith("RES_SCALE_SAFE_FROM=", StringComparison.OrdinalIgnoreCase));
        }
        // The note after the game's safe mode stepped down (RES_SCALE_SAFE_FROM=<old> next to RES_SCALE_AUTO=1); null = none.
        public static string SafeNote(List<string> other)
        {
            bool auto = false; string from = null;
            foreach (string l in other)
            {
                if (l.Equals("RES_SCALE_AUTO=1", StringComparison.OrdinalIgnoreCase)) auto = true;
                if (l.StartsWith("RES_SCALE_SAFE_FROM=", StringComparison.OrdinalIgnoreCase)) from = l.Substring(20).Trim();
            }
            if (!auto || string.IsNullOrEmpty(from)) return null;
            return "Safe mode lowered the resolution (it was " + (from == "3" ? "4K" : from == "2" ? "1440p" : from) +
                   ") after the game ran under 27 FPS for 10 seconds. Choose another on the Display tab.";
        }

        // The scale for this PC, and one line saying why (shown in the window's status line).
        public static int Pick(out string why)
        {
            Size s = PrimaryScreen();
            long vram = DedicatedVramMB();
            int scale = ForScreen(s.Width, s.Height, vram);
            why = "Resolution set for your screen (" + s.Width + " x " + s.Height + (vram > 0 ? ", " + vram + " MB video memory" : "") +
                  "): " + (scale == 3 ? "4K" : scale == 2 ? "1440p" : "720p") + ". Change it on the Display tab.";
            return scale;
        }
    }
    // ---- end AutoRes

    // ---- RemasterPreset: the "Remaster" look (owner 2026-11-29: "Yes, add the preset (Recommended)"). Off by default: nothing is
    // written until the player ticks it. Presentation-only keys only (each one is "presentation only" in jsp_session_registry.h, so
    // it never blocks or desyncs rollback); no *_LOG diagnostics. PACE is left out: the pacing lane found it worse at 60 Hz and only
    // an opt-in for 120/240 Hz screens (GFX_PACE_RESULTS.md). installer/tools/preset_test.py checks this block.
    static class RemasterPreset
    {
        public const int Stock = 0, On = 1, Custom = 2;
        // GRADE / BLOOM / LIGHT (toolkit 8003-8005, their defaults): the look of SHEET_remaster.jpg that the owner approved
        public static readonly string[] Keys = { "DOWNSAMPLE", "CEL_SMOOTH", "FX_SOFT", "SHADOW_PCF", "GRADE", "BLOOM", "LIGHT" };
        static readonly string[] Values = { "1", "1", "1", "1", "1", "1", "1" };
        public const int MinShadowScale = 2;   // SHADOW_PCF needs SHADOW_SCALE 2 or more; FX_SOFT needs FX_FULL (the window's Full-size effects box)
        public static string Value(string key) { int i = Array.IndexOf(Keys, key); return i < 0 ? null : Values[i]; }
        // What the key does when it is unset (the game's own look): DOWNSAMPLE is already 1 by default when RES_SCALE > 1.
        static bool IsStock(string key, string v)
        {
            if (v == null || v == "") return true;
            return key == "DOWNSAMPLE" ? v == "1" : v == "0";   // DOWNSAMPLE=0 is the old DXGI stretch, not the default
        }
        // On: every key at its preset value and both window options as the preset needs them. Stock: no key changes the look. Else Custom.
        public static int State(Func<string, string> get, bool fxFull, int shadowScale)
        {
            bool on = fxFull && shadowScale >= MinShadowScale, stock = true;
            for (int i = 0; i < Keys.Length; i++)
            {
                string v = get(Keys[i]);
                if (v != Values[i]) on = false;
                if (!IsStock(Keys[i], v)) stock = false;
            }
            return on ? On : stock ? Stock : Custom;
        }
    }
    // ---- end RemasterPreset
}
