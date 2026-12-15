using System;
using System.Text.RegularExpressions;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Localization;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;

namespace Sts2CombatAI;

/// <summary>
/// Dynamic language-aware display helpers driven by the game's active LocManager.Language.
/// Automatically renders native localized names (Simplified Chinese, English, etc.) for cards,
/// monsters, relics, potions, enchantments, events, and HUD labels.
/// </summary>
public static class E2Ev3Loc
{
    static readonly Regex BbCodeRegex = new(@"\[[^\]]+\]", RegexOptions.Compiled);

    public static string CurrentLanguage => LocManager.Instance?.Language ?? "";

    // UI language override from the settings panel ("" = follow game language, "zh" / "en" = forced).
    // Only affects the mod's own zh/en strings; localized game names keep using the game language.
    static string _langOverride = "";

    public static string LanguageOverride => _langOverride;

    public static void SetLanguageOverride(string? lang)
    {
        string v = (lang ?? "").Trim().ToLowerInvariant();
        _langOverride = v is "zh" or "en" ? v : "";
    }

    public static bool IsZh => _langOverride switch
    {
        "zh" => true,
        "en" => false,
        _ => CurrentLanguage.StartsWith("zh", StringComparison.OrdinalIgnoreCase),
    };

    /// <summary>Effective UI language tag (used in HUD state fingerprints so language switches refresh immediately).</summary>
    public static string EffectiveLanguage => IsZh ? "zh" : "en";

    public static string T(string zh, string en) => IsZh ? zh : en;

    public static string Clean(string? text)
    {
        if (string.IsNullOrWhiteSpace(text)) return "";
        return BbCodeRegex.Replace(text, "").Replace("\r", " ").Replace("\n", " ").Trim();
    }

    public static string FormatLoc(LocString? ls)
    {
        if (ls == null) return "";
        try { return Clean(ls.GetFormattedText()); }
        catch { return ""; }
    }

    public static string CardName(CardModel? c)
    {
        if (c == null) return "";
        string nm = "";
        try { nm = Clean(c.Title); } catch { }
        if (string.IsNullOrEmpty(nm))
            nm = c.Id.Entry;
        if (c.IsUpgraded && !nm.Contains('+'))
            nm += "+";
        if (c.Enchantment != null)
        {
            string en = EnchantName(c.Enchantment);
            if (!string.IsNullOrEmpty(en))
                nm += $"[{en}]";
        }
        return nm;
    }

    public static string MonsterName(Creature? cr, int fallbackIdx)
    {
        if (cr != null)
        {
            try
            {
                string nm = Clean(cr.Name);
                if (!string.IsNullOrEmpty(nm)) return nm;
            }
            catch { }
            try
            {
                string nm = FormatLoc(cr.Monster?.Title);
                if (!string.IsNullOrEmpty(nm)) return nm;
            }
            catch { }
            string entry = cr.Monster?.Id.Entry ?? "";
            if (!string.IsNullOrEmpty(entry)) return entry;
        }
        return T($"敌人{fallbackIdx + 1}", $"Enemy {fallbackIdx + 1}");
    }

    public static string RelicName(RelicModel? r)
    {
        if (r == null) return "";
        string nm = "";
        try { nm = FormatLoc(r.Title); } catch { }
        return !string.IsNullOrEmpty(nm) ? nm : r.Id.Entry;
    }

    public static string PotionName(PotionModel? p, int fallbackSlot = -1)
    {
        if (p != null)
        {
            string nm = "";
            try { nm = FormatLoc(p.Title); } catch { }
            if (!string.IsNullOrEmpty(nm)) return nm;
            return p.Id.Entry;
        }
        return fallbackSlot >= 0
            ? T($"槽位{fallbackSlot + 1}", $"Slot {fallbackSlot + 1}")
            : T("药水", "Potion");
    }

    public static string EnchantName(EnchantmentModel? e)
    {
        if (e == null) return "";
        string nm = "";
        try { nm = FormatLoc(e.Title); } catch { }
        return !string.IsNullOrEmpty(nm) ? nm : e.Id.Entry;
    }

    public static string EventName(EventModel? ev)
    {
        if (ev == null) return "";
        string nm = "";
        try { nm = FormatLoc(ev.Title); } catch { }
        return !string.IsNullOrEmpty(nm) ? nm : ev.Id.Entry;
    }

    public static string RestOptionName(RestSiteOption opt, string fallbackZh, string fallbackEn)
    {
        try
        {
            string nm = FormatLoc(opt.Title);
            if (!string.IsNullOrEmpty(nm)) return nm;
        }
        catch { }
        return T(fallbackZh, fallbackEn);
    }

    public static string MapPointName(MapPointType t) => t switch
    {
        MapPointType.Unknown => T("未知", "Unknown"),
        MapPointType.Shop => T("商店", "Shop"),
        MapPointType.Treasure => T("宝箱", "Treasure"),
        MapPointType.RestSite => T("篝火", "Rest"),
        MapPointType.Monster => T("战斗", "Combat"),
        MapPointType.Elite => T("精英", "Elite"),
        MapPointType.Boss => T("首领", "Boss"),
        MapPointType.Ancient => T("先古之民", "Ancient"),
        _ => t.ToString(),
    };

    public static string DeckSelectPurposeTag(int purpose, int remaining)
    {
        string p = purpose switch
        {
            1 => T("升级卡牌", "Upgrade"),
            2 => T("移除卡牌", "Remove"),
            3 => T("变化卡牌", "Transform"),
            4 => T("复制卡牌", "Duplicate"),
            5 => T("附魔卡牌", "Enchant"),
            6 => T("星盘变化", "Astrolabe"),
            7 => T("利爪变化", "Claws"),
            12 => T("移除卡牌(可选)", "Remove (Opt)"),
            _ => T("牌组选择", "Deck Select"),
        };
        return remaining > 1
            ? T($"{p}(剩{remaining})", $"{p} ({remaining} left)")
            : p;
    }

    public static string HandChoiceModeTag(int mode) => mode switch
    {
        1 => T("手牌消耗", "Exhaust Hand"),
        2 => T("手牌选择", "Select Hand"),
        5 => T("手牌消耗", "Exhaust Hand"),
        6 => T("手牌弃置", "Discard Hand"),
        8 => T("手牌减费", "Hand Select"),
        11 => T("手牌弃置", "Discard Hand"),
        12 => T("诡计选牌", "Hand Trick"),
        13 => T("噩梦复制", "Nightmare"),
        14 => T("熵增选牌", "Entropy"),
        15 => T("绽放变身", "Florescence"),
        18 => T("隐者弃牌", "The Hermit"),
        23 => T("雕刻打击(虚无)", "Sculpting Strike"),
        24 => T("瞬抓(保留)", "Snap (Retain)"),
        25 => T("变身(重放+1)", "Transfigure"),
        26 => T("退散(变仆从打击)", "Begone!"),
        28 => T("卫兵(变仆从牺牲)", "Guards"),
        29 => T("置于抽牌堆顶", "Put on Draw Top"),
        30 => T("传家宝锤(复制)", "Heirloom Hammer"),
        31 => T("抉择抉择(重放3次)", "Decisions, Decisions"),
        33 => T("拾荒(消耗换能量)", "Scavenge"),
        _ => T("手牌选择", "Hand Choice"),
    };

    public static string PileChoiceModeTag(int mode) => mode switch
    {
        3 => T("弃牌堆选牌", "Discard Pile"),
        7 => T("液态记忆", "Liquid Memories"),
        9 => T("抽牌堆选牌", "Draw Pile"),
        16 => T("气吟选牌", "Ki Chant"),
        17 => T("锁定选牌", "Locked In"),
        19 => T("掘墓取牌", "Graveblast"),
        20 => T("打捞取牌", "Dredge"),
        21 => T("净化消耗", "Cleanse"),
        22 => T("招魂变身", "Seance"),
        27 => T("冲锋(变仆从俯冲)", "Charge!!"),
        32 => T("既定结局(取牌)", "Foregone Conclusion"),
        34 => T("全息影像(弃牌堆取牌)", "Hologram"),
        _ => T("牌堆选牌", "Pile Choice"),
    };
}
