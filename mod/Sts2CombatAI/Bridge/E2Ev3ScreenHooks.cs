using System;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using HarmonyLib;
using MegaCrit.Sts2.Core.CardSelection;
using MegaCrit.Sts2.Core.Commands;
using MegaCrit.Sts2.Core.Context;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Models.Relics;

namespace Sts2CombatAI;

/// <summary>
/// Read-only Harmony context tracker for active CardSelectCmd / Relic / Potion card selections.
/// Pure observation (zero gameplay mutation): lets the Windows MOD know exact source &amp; purpose
/// for Toolbox, ChoicesParadox, Astrolabe, DollysMirror, Claws, PaelsTooth, Potions, etc.,
/// even when sts2.dll CardSelectCmd does not pass a `source` parameter.
/// </summary>
public sealed record ActiveSelectContext(
    string? PromptTable,
    string? PromptKey,
    string Method,
    EnchantmentModel? Enchantment,
    AbstractModel? Source,
    int EnchantmentAmount,
    bool Cancelable);

public static class E2Ev3ScreenHooks
{
    public static ActiveSelectContext? CurrentSelect { get; private set; }
    public static PotionModel? ActivePotion { get; private set; }
    public static RelicModel? ActiveRelic { get; private set; }

    static readonly System.Collections.Generic.Dictionary<ulong, PotionModel> _activePotionByPlayer = new();
    static readonly System.Collections.Generic.Dictionary<ulong, RelicModel> _activeRelicByPlayer = new();

    public static PotionModel? GetActivePotion(Player? p)
    {
        if (p != null && _activePotionByPlayer.TryGetValue(p.NetId, out var pot)) return pot;
        if (p == null || !LocalContext.NetId.HasValue || LocalContext.IsMe(p)) return ActivePotion;
        return null;
    }

    public static RelicModel? GetActiveRelic(Player? p)
    {
        if (p != null && _activeRelicByPlayer.TryGetValue(p.NetId, out var rel)) return rel;
        if (p == null || !LocalContext.NetId.HasValue || LocalContext.IsMe(p)) return ActiveRelic;
        return null;
    }

    public static void Install(Harmony harmony)
    {
        var hookFlags = BindingFlags.Static | BindingFlags.NonPublic;
        HarmonyMethod H(string name) => new(typeof(E2Ev3ScreenHooks).GetMethod(name, hookFlags)!);

        // 1. Track every CardSelectCmd overload that takes CardSelectorPrefs + FromHandForUpgrade (which omits CardSelectorPrefs!)
        foreach (var m in typeof(CardSelectCmd).GetMethods(BindingFlags.Public | BindingFlags.Static)
                     .Where(m => !m.ContainsGenericParameters && m.GetParameters().Any(p => p.ParameterType == typeof(CardSelectorPrefs))))
        {
            harmony.Patch(m, prefix: H(nameof(OnSelectPrefsStart)), postfix: H(nameof(OnSelectTaskWrap)));
        }
        var handUpg = typeof(CardSelectCmd).GetMethod(nameof(CardSelectCmd.FromHandForUpgrade), BindingFlags.Public | BindingFlags.Static);
        if (handUpg != null)
            harmony.Patch(handUpg, prefix: H(nameof(OnHandUpgradeStart)), postfix: H(nameof(OnSelectTaskWrap)));

        // 2. Track FromChooseACardScreen & FromChooseABundleScreen (Toolbox, Discovery, Potions, BrainLeech, ScrollBoxes)
        var chooseCard = typeof(CardSelectCmd).GetMethod(nameof(CardSelectCmd.FromChooseACardScreen), BindingFlags.Public | BindingFlags.Static);
        if (chooseCard != null)
            harmony.Patch(chooseCard, prefix: H(nameof(OnChooseCardStart)), postfix: H(nameof(OnSelectTaskWrap)));

        var chooseBundle = typeof(CardSelectCmd).GetMethod(nameof(CardSelectCmd.FromChooseABundleScreen), BindingFlags.Public | BindingFlags.Static);
        if (chooseBundle != null)
            harmony.Patch(chooseBundle, prefix: H(nameof(OnChooseBundleStart)), postfix: H(nameof(OnSelectTaskWrap)));

        // 3. Track active PotionModel (Attack/Skill/Power/Colorless/LiquidMemories/etc.)
        var potOnUse = typeof(PotionModel).GetMethod(nameof(PotionModel.OnUseWrapper), BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance);
        if (potOnUse != null)
            harmony.Patch(potOnUse, prefix: H(nameof(OnPotionStart)), postfix: H(nameof(OnPotionWrap)));

        // 4. Track Relics whose CardSelectCmd calls omit `source` (Astrolabe, DollysMirror, Claws, PaelsTooth, Toolbox, ChoicesParadox)
        foreach (var (rt, mn) in new (Type, string)[]
        {
            (typeof(Astrolabe), nameof(Astrolabe.AfterObtained)),
            (typeof(DollysMirror), nameof(DollysMirror.AfterObtained)),
            (typeof(Claws), nameof(Claws.AfterObtained)),
            (typeof(PaelsTooth), nameof(PaelsTooth.AfterObtained)),
            (typeof(Toolbox), nameof(Toolbox.BeforeHandDraw)),
            (typeof(ChoicesParadox), nameof(ChoicesParadox.AfterPlayerTurnStart)),
        })
        {
            var rm = rt.GetMethod(mn, BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly);
            if (rm != null)
                harmony.Patch(rm, prefix: H(nameof(OnRelicStart)), postfix: H(nameof(OnRelicWrap)));
        }
    }

    static bool IsLocalArgs(object[]? args)
    {
        if (args == null) return true;
        foreach (var a in args)
        {
            if (a is Player p)
                return LocalContext.IsMe(p) || !LocalContext.NetId.HasValue;
        }
        return true;
    }

    static bool IsMineOrSingleplayer(PotionModel p) => !LocalContext.NetId.HasValue || LocalContext.IsMine(p);
    static bool IsMineOrSingleplayer(RelicModel r) => !LocalContext.NetId.HasValue || LocalContext.IsMine(r);

    static void OnSelectPrefsStart(object[] __args, MethodBase __originalMethod)
    {
        if (!IsLocalArgs(__args)) return;
        var prefs = __args.FirstOrDefault(a => a is CardSelectorPrefs) is CardSelectorPrefs pr ? pr : default;
        var ps = __originalMethod.GetParameters();
        int si = Array.FindIndex(ps, q => q.Name == "source");
        int ai = Array.FindIndex(ps, q => q.Name == "amount" && q.ParameterType == typeof(int));
        int enchAmt = (ai >= 0 && ai < __args.Length && __args[ai] is int av) ? av : 0;
        var src = (si >= 0 && si < __args.Length ? __args[si] as AbstractModel : null)
            ?? (AbstractModel?)ActiveRelic
            ?? ActivePotion;
        CurrentSelect = new ActiveSelectContext(
            prefs.Prompt?.LocTable,
            prefs.Prompt?.LocEntryKey,
            __originalMethod.Name,
            __args.OfType<EnchantmentModel>().FirstOrDefault(),
            src,
            enchAmt,
            prefs.Cancelable);
    }

    static void OnHandUpgradeStart(object[] __args, MethodBase __originalMethod)
    {
        if (!IsLocalArgs(__args)) return;
        var ps = __originalMethod.GetParameters();
        int si = Array.FindIndex(ps, q => q.Name == "source");
        var src = (si >= 0 && si < __args.Length ? __args[si] as AbstractModel : null)
            ?? (AbstractModel?)ActiveRelic
            ?? ActivePotion;
        CurrentSelect = new ActiveSelectContext(
            "card_selection",
            "TO_UPGRADE",
            nameof(CardSelectCmd.FromHandForUpgrade),
            null,
            src,
            0,
            false);
    }

    static void OnChooseCardStart(object[] __args)
    {
        if (!IsLocalArgs(__args)) return;
        var src = (AbstractModel?)ActiveRelic ?? ActivePotion;
        CurrentSelect = new ActiveSelectContext(null, null, nameof(CardSelectCmd.FromChooseACardScreen), null, src, 0, false);
    }

    static void OnChooseBundleStart(object[] __args)
    {
        if (!IsLocalArgs(__args)) return;
        var src = (AbstractModel?)ActiveRelic ?? ActivePotion;
        CurrentSelect = new ActiveSelectContext(null, null, nameof(CardSelectCmd.FromChooseABundleScreen), null, src, 0, false);
    }

    static void OnSelectTaskWrap(object[] __args, object? __result)
    {
        if (!IsLocalArgs(__args)) return;
        if (__result is Task t)
        {
            var captured = CurrentSelect;
            _ = ClearWhenDone(t, captured);
        }
    }

    static async Task ClearWhenDone(Task t, ActiveSelectContext? captured)
    {
        try { await t; }
        catch { }
        finally
        {
            if (ReferenceEquals(CurrentSelect, captured))
                CurrentSelect = null;
        }
    }

    static void OnPotionStart(PotionModel __instance)
    {
        if (__instance?.Owner != null)
            _activePotionByPlayer[__instance.Owner.NetId] = __instance;
        if (IsMineOrSingleplayer(__instance!))
            ActivePotion = __instance;
    }
    static void OnPotionWrap(PotionModel __instance, ref Task __result)
    {
        if (__instance != null && (__instance.Owner != null || IsMineOrSingleplayer(__instance)))
            __result = PotionDone(__instance, __result);
    }
    static async Task PotionDone(PotionModel p, Task t)
    {
        try { await t; }
        finally
        {
            if (p.Owner != null && _activePotionByPlayer.TryGetValue(p.Owner.NetId, out var cur) && ReferenceEquals(cur, p))
                _activePotionByPlayer.Remove(p.Owner.NetId);
            if (ReferenceEquals(ActivePotion, p)) ActivePotion = null;
        }
    }

    static void OnRelicStart(RelicModel __instance)
    {
        if (__instance?.Owner != null)
            _activeRelicByPlayer[__instance.Owner.NetId] = __instance;
        if (IsMineOrSingleplayer(__instance!))
            ActiveRelic = __instance;
    }
    static void OnRelicWrap(RelicModel __instance, ref Task __result)
    {
        if (__instance != null && (__instance.Owner != null || IsMineOrSingleplayer(__instance)))
            __result = RelicDone(__instance, __result);
    }
    static async Task RelicDone(RelicModel r, Task t)
    {
        try { await t; }
        finally
        {
            if (r.Owner != null && _activeRelicByPlayer.TryGetValue(r.Owner.NetId, out var cur) && ReferenceEquals(cur, r))
                _activeRelicByPlayer.Remove(r.Owner.NetId);
            if (ReferenceEquals(ActiveRelic, r)) ActiveRelic = null;
        }
    }
}
