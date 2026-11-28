// RDRVR Launcher: the headset's OpenXR runtime and its refresh rate (2026-11-28): which runtime the mod uses (SteamVR,
// Meta Horizon Link, Virtual Desktop), chosen before each start.
//
// The mod picks its OpenXR runtime from the game folder's RDRVR_xr_runtime.txt: one line, a runtime manifest's path
// (src/core/xr.cpp select_runtime sets XR_RUNTIME_JSON from it); without the file, Windows' active runtime
// (HKLM\SOFTWARE\Khronos\OpenXR\1 ActiveRuntime). This launcher writes or removes that file only. Windows' own setting
// (the registry) is read, never written.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Windows.Forms;
using Microsoft.Win32;

namespace RdrvrLauncher {

public class RuntimeChoice {
    public string Name;      // "SteamVR", "Meta Horizon Link", ...
    public string Manifest;  // the manifest's path; "" = Windows' default (no file)
    public string Process;   // its server's process name ("" = none known)
    public string Use;       // what it is for
    public bool Installed;
    public bool Running;
}

public static class RuntimeFile {
    public const string FileName = "RDRVR_xr_runtime.txt";

    public static string PathIn(string gameDir) {
        return gameDir != null ? System.IO.Path.Combine(gameDir, FileName) : null;
    }

    // the first line as xr.cpp reads it: trailing CR, LF and spaces off, a UTF-8 BOM skipped; null without the file
    public static string Read(string path) {
        if (path == null || !File.Exists(path)) return null;
        byte[] b = File.ReadAllBytes(path);
        int start = b.Length >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF ? 3 : 0;
        string s = Encoding.UTF8.GetString(b, start, b.Length - start);
        int nl = s.IndexOfAny(new[] { '\r', '\n' });
        if (nl >= 0) s = s.Substring(0, nl);
        return s.TrimEnd(' ');
    }

    // "" removes the file (Windows' default); else one line, UTF-8 without a BOM, CRLF, through a .tmp and a replace
    public static void Write(string path, string manifest) {
        if (string.IsNullOrEmpty(manifest)) {
            if (File.Exists(path)) File.Delete(path);
            return;
        }
        string tmp = path + ".tmp";
        File.WriteAllBytes(tmp, new UTF8Encoding(false).GetBytes(manifest + "\r\n"));
        if (File.Exists(path)) File.Replace(tmp, path, null);
        else File.Move(tmp, path);
    }
}

public static class Runtimes {
    const string KhronosKey = @"SOFTWARE\Khronos\OpenXR\1";

    static string Reg(RegistryHive hive, string sub, string value) {
        try {
            using (RegistryKey root = RegistryKey.OpenBaseKey(hive, RegistryView.Registry64))
            using (RegistryKey k = root.OpenSubKey(sub)) return k != null ? k.GetValue(value) as string : null;
        } catch (Exception) {
            return null;
        }
    }

    // Windows' active OpenXR runtime (read only)
    public static string WindowsActive() {
        return Reg(RegistryHive.LocalMachine, KhronosKey, "ActiveRuntime");
    }

    // the runtimes Windows lists as installed (their manifests' paths are the value names; read only)
    public static List<string> Available() {
        List<string> l = new List<string>();
        foreach (RegistryHive hive in new[] { RegistryHive.LocalMachine, RegistryHive.CurrentUser }) {
            try {
                using (RegistryKey root = RegistryKey.OpenBaseKey(hive, RegistryView.Registry64))
                using (RegistryKey k = root.OpenSubKey(KhronosKey + @"\AvailableRuntimes")) {
                    if (k == null) continue;
                    foreach (string n in k.GetValueNames())
                        if (!l.Any(x => string.Equals(x, n, StringComparison.OrdinalIgnoreCase))) l.Add(n);
                }
            } catch (Exception) {
            }
        }
        return l;
    }

    static string SteamVrManifest() {
        string steam = Reg(RegistryHive.CurrentUser, @"Software\Valve\Steam", "SteamPath");
        if (string.IsNullOrEmpty(steam)) return null;
        return System.IO.Path.Combine(steam.Replace('/', '\\'), "steamapps", "common", "SteamVR", "steamxr_win64.json");
    }

    static bool Running(string process) {
        if (string.IsNullOrEmpty(process)) return false;
        try {
            return Process.GetProcessesByName(process).Length > 0;
        } catch (Exception) {
            return false;
        }
    }

    // a known runtime by its manifest's file name
    public static string NameOf(string manifest) {
        if (string.IsNullOrEmpty(manifest)) return "none";
        string f = System.IO.Path.GetFileName(manifest).ToLowerInvariant();
        if (f == "steamxr_win64.json") return "SteamVR";
        if (f == "oculus_openxr_64.json") return "Meta Horizon Link";
        if (f == "virtualdesktop-openxr.json") return "Virtual Desktop";
        return System.IO.Path.GetFileName(manifest);
    }

    // The choices: Windows' default first, then the known runtimes (where Windows lists them, else their usual place),
    // then any other runtime Windows lists, then the file's own line if it names none of them (a test's simulator)
    public static List<RuntimeChoice> List(string current) {
        List<string> avail = Available();
        Func<string, string, string> find = (file, usual) => {
            string a = avail.FirstOrDefault(x => string.Equals(System.IO.Path.GetFileName(x), file, StringComparison.OrdinalIgnoreCase));
            return a ?? usual;
        };
        List<RuntimeChoice> l = new List<RuntimeChoice>();
        string active = WindowsActive();
        l.Add(new RuntimeChoice { Name = "Windows default (" + NameOf(active) + ")", Manifest = "", Installed = !string.IsNullOrEmpty(active),
                                  Use = "whatever Windows has as its OpenXR runtime" + (string.IsNullOrEmpty(active) ? " (none set)" : ": " + active) });
        l.Add(new RuntimeChoice { Name = "SteamVR", Manifest = find("steamxr_win64.json", SteamVrManifest()), Process = "vrserver",
                                  Use = "Meta Horizon Link or Air Link with SteamVR, Steam Link, Pico Connect, Virtual Desktop in SteamVR mode" });
        l.Add(new RuntimeChoice { Name = "Meta Horizon Link (direct, without SteamVR)",
                                  Manifest = find("oculus_openxr_64.json", @"C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json"),
                                  Process = "OVRServer_x64", Use = "a Quest over Link or Air Link, straight to Meta's runtime (SteamVR not needed)" });
        l.Add(new RuntimeChoice { Name = "Virtual Desktop",
                                  Manifest = find("virtualdesktop-openxr.json", @"C:\Program Files\Virtual Desktop Streamer\OpenXR\virtualdesktop-openxr.json"),
                                  Process = "VirtualDesktop.Streamer", Use = "a Quest streamed by Virtual Desktop (VDXR), with the headset connected" });
        foreach (string a in avail)
            if (!l.Any(c => string.Equals(c.Manifest, a, StringComparison.OrdinalIgnoreCase)))
                l.Add(new RuntimeChoice { Name = "Other: " + System.IO.Path.GetFileName(a), Manifest = a, Use = "a runtime Windows lists as installed" });
        if (!string.IsNullOrEmpty(current) && !l.Any(c => string.Equals(c.Manifest, current, StringComparison.OrdinalIgnoreCase)))
            l.Add(new RuntimeChoice { Name = "As the file has it: " + System.IO.Path.GetFileName(current), Manifest = current, Use = "the line in " + RuntimeFile.FileName });
        foreach (RuntimeChoice c in l) {
            if (c.Manifest != "") c.Installed = !string.IsNullOrEmpty(c.Manifest) && File.Exists(c.Manifest);
            c.Running = Running(c.Process);
        }
        return l;
    }

    // [XR] RefreshRate (xr.cpp load_refresh_rate: the nearest rate the runtime offers; 0 = its own): the Quest 3's rates
    public static readonly int[] Rates = { 0, 72, 80, 90, 120 };

    public static void AddRows(MainForm form, TableLayoutPanel t, Settings s, ToolTip tips) {
        ComboBox rt = new WheelCombo { DropDownStyle = ComboBoxStyle.DropDownList, Width = 340 };
        Label info = new Label { AutoSize = true, ForeColor = SystemColors.GrayText, MaximumSize = new Size(760, 0), Margin = new Padding(0, 2, 0, 8) };
        ComboBox hz = new WheelCombo { DropDownStyle = ComboBoxStyle.DropDownList, Width = 340 };
        foreach (int r in Rates) hz.Items.Add(r == 0 ? "The runtime's own" : r + " Hz");
        Label hzInfo = new Label { AutoSize = true, ForeColor = SystemColors.GrayText, MaximumSize = new Size(760, 0), Margin = new Padding(0, 2, 0, 8),
                                   Text = "The mod asks for the nearest rate the runtime offers (Meta's runtime offers 72, 80, 90 and 120 on a Quest 3). SteamVR " +
                                          "usually offers just one, the rate set in SteamVR's own settings, so set it there. Applies at the next start." };
        List<RuntimeChoice> choices = new List<RuntimeChoice>();
        bool busy = false;
        Action refresh = () => {
            busy = true;
            string cur = s.RuntimeGet();
            choices = List(s.RuntimeSaved());
            if (s.RuntimeEdit != null && !choices.Any(c => string.Equals(c.Manifest, cur, StringComparison.OrdinalIgnoreCase)))
                choices = List(cur);
            rt.Items.Clear();
            foreach (RuntimeChoice c in choices)
                rt.Items.Add(c.Name + (c.Manifest == "" ? "" : !c.Installed ? "  (not installed)" : c.Running ? "  (running now)" : ""));
            int sel = choices.FindIndex(c => string.Equals(c.Manifest, cur ?? "", StringComparison.OrdinalIgnoreCase));
            rt.SelectedIndex = sel >= 0 ? sel : 0;
            RuntimeChoice ch = choices[rt.SelectedIndex];
            string text = "For " + ch.Use + ".";
            if (ch.Manifest != "") text += "\r\nWrites " + RuntimeFile.FileName + " in the game folder: " + ch.Manifest;
            else text += "\r\nRemoves " + RuntimeFile.FileName + " from the game folder, so the mod asks Windows.";
            if (ch.Manifest != "" && !ch.Installed) text += "\r\nNot found on this PC: the game would start flat. Pick another.";
            else if (!string.IsNullOrEmpty(ch.Process) && !ch.Running) text += "\r\nIts program is not running now: start it (and connect the headset) before the game, or the game starts flat.";
            text += "\r\nWindows' own setting is never changed. Applies at the next start" + (AtStart.Active ? " (this one: the game reads it after this window)." : ".");
            info.Text = text;
            info.ForeColor = ch.Manifest != "" && !ch.Installed ? Color.Firebrick : SystemColors.GrayText;
            double want = 0;
            double.TryParse(s.Get("XR", "RefreshRate", "0"), NumberStyles.Float, CultureInfo.InvariantCulture, out want);
            int best = 0;
            for (int i = 1; i < Rates.Length; ++i)
                if (Math.Abs(Rates[i] - want) < Math.Abs(Rates[best] - want)) best = i;
            hz.SelectedIndex = want <= 0 ? 0 : best;
            busy = false;
        };
        rt.SelectedIndexChanged += (o, e) => {
            if (busy || rt.SelectedIndex < 0 || rt.SelectedIndex >= choices.Count) return;
            s.RuntimeSet(choices[rt.SelectedIndex].Manifest);
        };
        hz.SelectedIndexChanged += (o, e) => {
            if (busy || hz.SelectedIndex < 0) return;
            s.Set("XR", "RefreshRate", Rates[hz.SelectedIndex].ToString(CultureInfo.InvariantCulture));
        };
        refresh();
        form.ResolutionRefresh += refresh;
        s.Changed += (id, v) => {
            if (id == Settings.RuntimeId || id.Equals("XR/RefreshRate", StringComparison.OrdinalIgnoreCase)) refresh();
        };
        t.Controls.Add(new Label { Text = "Headset runtime", AutoSize = true, Margin = new Padding(0, 6, 8, 0) }, 0, t.RowCount);
        t.Controls.Add(rt, 1, t.RowCount);
        t.RowCount++;
        t.Controls.Add(info, 1, t.RowCount);
        t.RowCount++;
        t.Controls.Add(new Label { Text = "Refresh rate  (at the next start)", AutoSize = true, Margin = new Padding(0, 6, 8, 0) }, 0, t.RowCount);
        t.Controls.Add(hz, 1, t.RowCount);
        t.RowCount++;
        t.Controls.Add(hzInfo, 1, t.RowCount);
        t.RowCount++;
        tips.SetToolTip(rt, "Which OpenXR runtime the mod uses. SteamVR works for most links; Meta Horizon Link direct skips SteamVR on a Quest over Link.");
    }

    // the self-test's checks (SelfTest.Run): the file's reader and writer on a copy in the scratch folder
    public static void SelfTest(string dir, Action<string, bool, string> check) {
        string p = System.IO.Path.Combine(dir, RuntimeFile.FileName);
        if (File.Exists(p)) File.Delete(p);
        check("runtime file: none is Windows' default", RuntimeFile.Read(p) == null, null);
        RuntimeFile.Write(p, @"C:\Program Files (x86)\Steam\steamapps\common\SteamVR\steamxr_win64.json");
        byte[] b = File.ReadAllBytes(p);
        check("runtime file: one line, CRLF, no BOM", b.Length > 3 && b[0] == (byte)'C' && b[b.Length - 2] == 13 && b[b.Length - 1] == 10 &&
                                                       Encoding.UTF8.GetString(b).Count(c => c == '\n') == 1, null);
        check("runtime file: read back as written", RuntimeFile.Read(p) == @"C:\Program Files (x86)\Steam\steamapps\common\SteamVR\steamxr_win64.json", RuntimeFile.Read(p));
        RuntimeFile.Write(p, @"C:\Program Files\Oculus\Support\oculus-runtime\oculus_openxr_64.json");
        check("runtime file: replaced, no .tmp left", RuntimeFile.Read(p).EndsWith("oculus_openxr_64.json") && !File.Exists(p + ".tmp"), RuntimeFile.Read(p));
        File.WriteAllBytes(p, new byte[] { 0xEF, 0xBB, 0xBF, (byte)'X', (byte)' ', 13, 10, (byte)'Y' });
        check("runtime file: a BOM and trailing spaces skipped, as xr.cpp reads it", RuntimeFile.Read(p) == "X", RuntimeFile.Read(p));
        RuntimeFile.Write(p, "");
        check("runtime file: Windows' default removes it", !File.Exists(p), null);
        check("runtime names", NameOf(@"a\steamxr_win64.json") == "SteamVR" && NameOf(@"b\OCULUS_OPENXR_64.json") == "Meta Horizon Link" &&
                               NameOf(@"c\virtualdesktop-openxr.json") == "Virtual Desktop", null);
        List<RuntimeChoice> l = List(null);
        check("runtime choices: Windows' default, SteamVR, Meta, Virtual Desktop first", l.Count >= 4 && l[0].Manifest == "" && l[1].Name == "SteamVR" &&
                                                                                          l[2].Name.StartsWith("Meta") && l[3].Name == "Virtual Desktop",
              string.Join(" | ", l.Select(c => c.Name + (c.Installed ? " installed" : "") + (c.Running ? " running" : ""))));
        List<RuntimeChoice> l2 = List(@"D:\sim\simxr.json");
        check("runtime choices: a file naming none of them is kept as a choice", l2.Last().Manifest == @"D:\sim\simxr.json", l2.Last().Name);
    }
}
}
