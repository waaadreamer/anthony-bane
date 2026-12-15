using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Sts2CombatAI;

/// <summary>
/// Persistent user settings for the Anthony's Bane HUD (stored next to the mod DLL as ai_config.json).
/// Mirrors the SpireAdvisor style settings: feature toggles, pacing presets, HUD/advice tuning and rebindable hotkeys.
/// Auto-play itself is NEVER persisted as enabled (safety: takeover is always opt-in per session).
/// </summary>
public sealed class AiConfig
{
    static readonly JsonSerializerOptions JsonOpts = new()
    {
        WriteIndented = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
    };

    // --- Language of the mod's own UI ("auto" = follow game language, "zh" / "en" = forced) ---
    [JsonPropertyName("language")] public string Language { get; set; } = "auto";

    // --- Feature toggles (persisted, safe) ---
    [JsonPropertyName("hud_visible")] public bool HudVisible { get; set; } = true;
    [JsonPropertyName("highlight_enabled")] public bool HighlightEnabled { get; set; } = true;
    [JsonPropertyName("win_chart_visible")] public bool WinChartVisible { get; set; } = true;
    [JsonPropertyName("expanded_rows")] public bool Expanded { get; set; } = false;
    [JsonPropertyName("think_level")] public int ThinkLevel { get; set; } = 3; // 0=Off 1=Low(P2) 2=Medium(P1) 3=High(P0)

    // --- HUD / advice display ---
    [JsonPropertyName("compact_rows")] public int CompactMaxRows { get; set; } = 3;            // 1..6
    [JsonPropertyName("compact_min_prob")] public float CompactMinProb { get; set; } = 0.02f;  // 0..0.30
    [JsonPropertyName("refresh_interval_ms")] public int RefreshIntervalMs { get; set; } = 180; // 60..1000
    [JsonPropertyName("hud_scale")] public float HudScale { get; set; } = 1.0f;                 // 0.75..1.5

    // --- In-scene highlights ---
    [JsonPropertyName("highlight_runner_up")] public bool HighlightRunnerUp { get; set; } = true;
    [JsonPropertyName("runner_up_min_prob")] public float RunnerUpMinProb { get; set; } = 0.18f; // 0.05..0.60

    // --- Auto-play pacing: master multiplier + per-scene multipliers (1.0 = upstream default timings) ---
    // --- Auto-play action delays in milliseconds (SpireAdvisor style; defaults match the upstream timings) ---
    [JsonPropertyName("delay_combat_card_ms")] public int DelayCombatCardMs { get; set; } = 300;     // play a card / use a potion
    [JsonPropertyName("delay_combat_end_turn_ms")] public int DelayCombatEndTurnMs { get; set; } = 900;  // end the turn
    [JsonPropertyName("delay_card_select_ms")] public int DelayCardSelectMs { get; set; } = 350;     // card / reward / relic / deck picks
    [JsonPropertyName("delay_macro_ms")] public int DelayMacroMs { get; set; } = 550;               // shop / event / rest / chest actions
    [JsonPropertyName("delay_proceed_ms")] public int DelayProceedMs { get; set; } = 650;           // proceed / continue / leave buttons
    [JsonPropertyName("delay_map_ms")] public int DelayMapMs { get; set; } = 1050;                 // map node travel
    [JsonPropertyName("delay_menu_ms")] public int DelayMenuMs { get; set; } = 700;               // loop menu: mode / character / back
    [JsonPropertyName("delay_menu_start_ms")] public int DelayMenuStartMs { get; set; } = 2200;     // auto new-run wait (Embark)
    [JsonPropertyName("delay_game_over_ms")] public int DelayGameOverMs { get; set; } = 1200;      // game over summary & continue

    // --- Continuous loop restart target (only used when the user turns Loop ON) ---
    [JsonPropertyName("loop_character")] public string LoopCharacter { get; set; } = "AUTO"; // AUTO = follow last run
    [JsonPropertyName("loop_ascension")] public int LoopAscension { get; set; } = -1;        // -1 = follow last run

    // --- Rebindable hotkeys (Godot key names, e.g. F8 / A / Escape) ---
    [JsonPropertyName("key_toggle_hud")] public string KeyToggleHud { get; set; } = "F8";
    [JsonPropertyName("key_highlight")] public string KeyHighlight { get; set; } = "F7";
    [JsonPropertyName("key_think")] public string KeyThink { get; set; } = "F9";
    [JsonPropertyName("key_refresh")] public string KeyRefresh { get; set; } = "F10";
    [JsonPropertyName("key_settings")] public string KeySettings { get; set; } = "F11";
    [JsonPropertyName("key_cycle_auto")] public string KeyCycleAuto { get; set; } = "F4";
    [JsonPropertyName("key_single_step")] public string KeySingleStep { get; set; } = "F5";
    [JsonPropertyName("key_combat_auto")] public string KeyCombatAuto { get; set; } = "F6";

    public static readonly (string Id, string Zh, string En)[] CharacterOptions =
    {
        ("AUTO", "跟随上局", "Follow Last"),
        ("IRONCLAD", "铁甲战士", "Ironclad"),
        ("SILENT", "静默猎手", "Silent"),
        ("DEFECT", "故障机器人", "Defect"),
        ("FOOL", "愚者", "Fool"),
        ("REGENT", "储君", "Regent"),
        ("NECROBINDER", "亡灵契约师", "Necrobinder"),
    };

    public void Clamp()
    {
        ThinkLevel = Math.Clamp(ThinkLevel, 0, 3);
        CompactMaxRows = Math.Clamp(CompactMaxRows, 1, 6);
        CompactMinProb = Math.Clamp(CompactMinProb, 0f, 0.30f);
        RefreshIntervalMs = Math.Clamp(RefreshIntervalMs, 60, 1000);
        HudScale = Math.Clamp(HudScale, 0.75f, 1.5f);
        RunnerUpMinProb = Math.Clamp(RunnerUpMinProb, 0.05f, 0.60f);
        DelayCombatCardMs = Math.Clamp(DelayCombatCardMs, 50, 5000);
        DelayCombatEndTurnMs = Math.Clamp(DelayCombatEndTurnMs, 50, 5000);
        DelayCardSelectMs = Math.Clamp(DelayCardSelectMs, 50, 5000);
        DelayMacroMs = Math.Clamp(DelayMacroMs, 50, 10000);
        DelayProceedMs = Math.Clamp(DelayProceedMs, 50, 5000);
        DelayMapMs = Math.Clamp(DelayMapMs, 50, 10000);
        DelayMenuMs = Math.Clamp(DelayMenuMs, 50, 10000);
        DelayMenuStartMs = Math.Clamp(DelayMenuStartMs, 500, 15000);
        DelayGameOverMs = Math.Clamp(DelayGameOverMs, 500, 15000);
        LoopAscension = Math.Clamp(LoopAscension, -1, 10);
        string lang = (Language ?? "auto").Trim().ToLowerInvariant();
        Language = lang is "zh" or "en" or "auto" ? lang : "auto";
        string ch = (LoopCharacter ?? "AUTO").Trim().ToUpperInvariant();
        LoopCharacter = string.IsNullOrEmpty(ch) ? "AUTO" : ch;
        KeyToggleHud = NormalizeKey(KeyToggleHud, "F8");
        KeyHighlight = NormalizeKey(KeyHighlight, "F7");
        KeyThink = NormalizeKey(KeyThink, "F9");
        KeyRefresh = NormalizeKey(KeyRefresh, "F10");
        KeySettings = NormalizeKey(KeySettings, "F11");
        KeyCycleAuto = NormalizeKey(KeyCycleAuto, "F4");
        KeySingleStep = NormalizeKey(KeySingleStep, "F5");
        KeyCombatAuto = NormalizeKey(KeyCombatAuto, "F6");
    }

    static readonly System.Collections.Generic.Dictionary<string, string> KeyNameCache = new();

    static string NormalizeKey(string? name, string fallback)
    {
        if (string.IsNullOrWhiteSpace(name)) return fallback;
        string t = name.Trim();
        if (KeyNameCache.TryGetValue(t, out string? cached)) return cached;
        var k = ParseKey(t);
        string canon;
        if (k == Godot.Key.None)
        {
            canon = fallback;
        }
        else
        {
            // Canonical string form (e.g. "F8", "A", "Escape")
            try { canon = Godot.OS.GetKeycodeString(k); } catch { canon = t; }
            if (string.IsNullOrWhiteSpace(canon)) canon = t;
        }
        if (KeyNameCache.Count < 256) KeyNameCache[t] = canon;
        return canon;
    }

    public static Godot.Key ParseKey(string? name)
    {
        if (string.IsNullOrWhiteSpace(name)) return Godot.Key.None;
        try
        {
            var k = Godot.OS.FindKeycodeFromString(name.Trim());
            if (k != Godot.Key.None) return k;
        }
        catch { }
        try
        {
            if (Enum.TryParse<Godot.Key>(name.Trim(), ignoreCase: true, out var k2) && k2 != Godot.Key.None)
                return k2;
        }
        catch { }
        return Godot.Key.None;
    }

    public static string KeyName(Godot.Key k)
    {
        if (k == Godot.Key.None) return "-";
        try
        {
            string s = Godot.OS.GetKeycodeString(k);
            if (!string.IsNullOrWhiteSpace(s)) return s;
        }
        catch { }
        return k.ToString();
    }

    public static AiConfig Load(string path)
    {
        AiConfig cfg;
        try
        {
            if (File.Exists(path))
            {
                cfg = JsonSerializer.Deserialize<AiConfig>(File.ReadAllText(path), JsonOpts) ?? new AiConfig();
            }
            else
            {
                cfg = new AiConfig();
                cfg.Save(path);
            }
        }
        catch
        {
            cfg = new AiConfig();
        }
        cfg.Clamp();
        return cfg;
    }

    public void Save(string path)
    {
        try
        {
            Clamp();
            string? dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            File.WriteAllText(path, JsonSerializer.Serialize(this, JsonOpts));
        }
        catch { }
    }

    /// <summary>Restores every adjustable option to its default (hotkeys included; safety-sensitive switches stay conservative).</summary>
    public void ResetToDefaults()
    {
        var d = new AiConfig();
        Language = d.Language;
        HudVisible = d.HudVisible;
        HighlightEnabled = d.HighlightEnabled;
        WinChartVisible = d.WinChartVisible;
        Expanded = d.Expanded;
        ThinkLevel = d.ThinkLevel;
        CompactMaxRows = d.CompactMaxRows;
        CompactMinProb = d.CompactMinProb;
        RefreshIntervalMs = d.RefreshIntervalMs;
        HudScale = d.HudScale;
        HighlightRunnerUp = d.HighlightRunnerUp;
        RunnerUpMinProb = d.RunnerUpMinProb;
        DelayCombatCardMs = d.DelayCombatCardMs;
        DelayCombatEndTurnMs = d.DelayCombatEndTurnMs;
        DelayCardSelectMs = d.DelayCardSelectMs;
        DelayMacroMs = d.DelayMacroMs;
        DelayProceedMs = d.DelayProceedMs;
        DelayMapMs = d.DelayMapMs;
        DelayMenuMs = d.DelayMenuMs;
        DelayMenuStartMs = d.DelayMenuStartMs;
        DelayGameOverMs = d.DelayGameOverMs;
        LoopCharacter = d.LoopCharacter;
        LoopAscension = d.LoopAscension;
        KeyToggleHud = d.KeyToggleHud;
        KeyHighlight = d.KeyHighlight;
        KeyThink = d.KeyThink;
        KeyRefresh = d.KeyRefresh;
        KeySettings = d.KeySettings;
        KeyCycleAuto = d.KeyCycleAuto;
        KeySingleStep = d.KeySingleStep;
        KeyCombatAuto = d.KeyCombatAuto;
    }
}
