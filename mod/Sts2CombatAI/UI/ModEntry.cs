using System;
using System.IO;
using System.Reflection;
using Godot;
using HarmonyLib;
using MegaCrit.Sts2.Core.Modding;
using MegaCrit.Sts2.Core.Nodes;

namespace Sts2CombatAI;

/// <summary>
/// Steam MOD entry point for STS2 E2E v3.1 AI Advisor (Ironclad + The Silent + The Fool + The Necrobinder + The Regent + The Defect).
/// Initializes read-only Harmony selection hooks, loads sts2_mcts.dll + STSN v25 weights,
/// and attaches the floating HUD overlay (AdvisorOverlay) to NGame.Instance.
/// </summary>
[ModInitializer(nameof(Initialize))]
public static class ModEntry
{
    static bool _initialized;
    static bool _hostModelsLoaded;
    static string _modDir = ".";
    static Harmony? _harmony;
    static AdvisorOverlay? _overlay;

    public static void Initialize()
    {
        if (_initialized) return;
        _initialized = true;
        try
        {
            _modDir = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location) ?? ".";

            _harmony = new Harmony("com.sts2rl.combat_ai_v31");
            E2Ev3ScreenHooks.Install(_harmony);
            Coop.CoopSts2Transport.InstallHooks(_harmony);
            Coop.VirtualAiPeer.InstallHooks(_harmony);
            Coop.AiTeammateChoiceResponder.InstallHooks(_harmony);
            Coop.CoopCoordinator.Initialize(_modDir);

            var post = typeof(ModEntry).GetMethod(nameof(OnNodeReady), BindingFlags.Static | BindingFlags.NonPublic)!;
            var bf = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;

            var onGameReady = typeof(NGame).GetMethod("_Ready", bf);
            if (onGameReady != null)
                _harmony.Patch(onGameReady, postfix: new HarmonyMethod(post));

            var onRunReady = typeof(NRun).GetMethod("_Ready", bf);
            if (onRunReady != null)
                _harmony.Patch(onRunReady, postfix: new HarmonyMethod(post));

            if (Coop.CoopCoordinator.ConfiguredRole == "guest")
            {
                // A4 P1-6: Thin Guest mode skips loading local models at startup (lazy-loaded if hosting AI Teammate!)
                GD.Print("[Sts2CombatAI] Configured as 2P Guest -> deferred loading local 1P/2P neural models.");
            }
            else
            {
                EnsureHostModelsLoaded();
            }

            if (NGame.Instance != null)
                EnsureOverlayAttached(NGame.Instance);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI] Init failed: {ex}");
        }
    }

    public static void EnsureHostModelsLoaded()
    {
        if (_hostModelsLoaded) return;
        _hostModelsLoaded = true;
        try
        {
            string modDir = _modDir;
            string? unifiedBin = Path.Combine(modDir, "all_6char_a10_e2e_v40_stsn26.bin");
            if (!File.Exists(unifiedBin)) unifiedBin = Path.Combine(modDir, "unified_a10_e2e_v40_stsn26.bin");
            if (!File.Exists(unifiedBin)) unifiedBin = null;

            string? ironcladBin = Path.Combine(modDir, "ironclad_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(ironcladBin)) ironcladBin = Path.Combine(modDir, "e2e_v31_live.bin");
            if (!File.Exists(ironcladBin)) ironcladBin = Path.Combine(modDir, "ironclad_ppo.bin");
            if (!File.Exists(ironcladBin)) ironcladBin = null;

            string? silentBin = Path.Combine(modDir, "silent_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(silentBin)) silentBin = null;

            string? foolBin = Path.Combine(modDir, "fool_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(foolBin)) foolBin = null;

            string? necroBin = Path.Combine(modDir, "necrobinder_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(necroBin)) necroBin = null;

            string? regentBin = Path.Combine(modDir, "regent_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(regentBin)) regentBin = null;

            string? defectBin = Path.Combine(modDir, "defect_a10_e2e_v31_stsn25.bin");
            if (!File.Exists(defectBin)) defectBin = null;

            if (unifiedBin != null)
            {
                E2Ev3ModAdvisor.InitUnified(unifiedBin, useInt8: 1);
                GD.Print($"[Sts2CombatAI] Loaded E2E v4.0 Unified 6-Char Foundation model: {unifiedBin}");
            }
            else if (ironcladBin != null || silentBin != null || foolBin != null || necroBin != null || regentBin != null || defectBin != null)
            {
                E2Ev3ModAdvisor.InitHexa(ironcladBin, silentBin, foolBin, necroBin, regentBin, defectBin, useInt8: 0);
                GD.Print($"[Sts2CombatAI] Loaded E2E v3.1 models: Ironclad={ironcladBin ?? "none"}, Silent={silentBin ?? "none"}, Fool={foolBin ?? "none"}, Necrobinder={necroBin ?? "none"}, Regent={regentBin ?? "none"}, Defect={defectBin ?? "none"}");
            }
            else
            {
                GD.Print($"[Sts2CombatAI] No local 1P model files in {modDir} (OK for 2P-only / Thin Guest mode).");
            }

            string? coopBin = Path.Combine(modDir, "coop_2p_a10_v3_43f_bppo_sota_140m_stsn27.bin");
            if (!File.Exists(coopBin))
            {
                coopBin = null;
                try
                {
                    var found = Directory.GetFiles(modDir, "coop_2p*.bin");
                    Array.Sort(found, StringComparer.OrdinalIgnoreCase);
                    if (found.Length > 0) coopBin = found[^1];
                }
                catch { }
            }
            if (coopBin != null)
            {
                Coop.CoopNativeCore.Init(coopBin, useInt8: 1);
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI] EnsureHostModelsLoaded failed: {ex}");
        }
    }

    static void OnNodeReady(Node __instance)
    {
        EnsureOverlayAttached((Node?)NGame.Instance ?? __instance);
    }

    static void EnsureOverlayAttached(Node host)
    {
        try
        {
            if (_overlay != null && _overlay.IsAttached) return;
            _overlay = new AdvisorOverlay();
            _overlay.Attach(host);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI] Failed to attach AdvisorOverlay: {ex}");
        }
    }
}
