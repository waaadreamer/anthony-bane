using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using Godot;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Events;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Nodes;
using MegaCrit.Sts2.Core.Nodes.Cards;
using MegaCrit.Sts2.Core.Nodes.Cards.Holders;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.CommonUi;
using MegaCrit.Sts2.Core.Nodes.Events;
using MegaCrit.Sts2.Core.Nodes.Events.Custom;
using MegaCrit.Sts2.Core.Nodes.Events.Custom.CrystalSphere;
using MegaCrit.Sts2.Core.Nodes.GodotExtensions;
using MegaCrit.Sts2.Core.Nodes.Potions;
using MegaCrit.Sts2.Core.Nodes.Relics;
using MegaCrit.Sts2.Core.Nodes.RestSite;
using MegaCrit.Sts2.Core.Nodes.Rewards;
using MegaCrit.Sts2.Core.Nodes.Rooms;
using MegaCrit.Sts2.Core.Nodes.Screens;
using MegaCrit.Sts2.Core.Nodes.Screens.CardSelection;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Nodes.Screens.Shops;
using MegaCrit.Sts2.Core.Nodes.Screens.TreasureRoomRelic;
using MegaCrit.Sts2.Core.Nodes.TreasureRooms;
using MegaCrit.Sts2.Core.Rewards;

namespace Sts2CombatAI;

/// <summary>
/// Full-coverage, non-intrusive in-scene visual highlighter rendered on its own CanvasLayer (Layer=115).
/// Covers Combat (cards, enemy targets + curved arrow, potions, End Turn, hand select + confirm),
/// Card Rewards &amp; Selection (cards, bundles, Skip / Singing Bowl / Reroll / Confirm / Cancel),
/// Events &amp; Ancients (options &amp; proceed), Shop &amp; Fake Shop (Hitbox-aligned items, open rug, Back / Leave),
/// Rest Site (options &amp; Leave), Rewards Screen (reward buttons &amp; Proceed), Treasure &amp; Relic Select,
/// Map nodes, and Crystal Sphere cells — with automatic async-spawn retry locking.
/// </summary>
public sealed class SceneHighlighter
{
    const BindingFlags BF = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;

    // Reflection caches verified against sts2.dll v0.114.0
    static readonly PropertyInfo? PMapPoint = typeof(NMapPoint).GetProperty("Point", BF);
    static readonly PropertyInfo? PMerchSlotVisual = typeof(NMerchantSlot).GetProperty("Visual", BF);
    static readonly PropertyInfo? PEventBtnIndex = typeof(NEventOptionButton).GetProperty("Index", BF);
    static readonly FieldInfo? FEventBtnImage = typeof(NEventOptionButton).GetField("_image", BF);
    static readonly FieldInfo? FRestBtnVisuals = typeof(NRestSiteButton).GetField("_visuals", BF);
    static readonly FieldInfo? FProceedBtnImage = typeof(NProceedButton).GetField("_buttonImage", BF);
    static readonly FieldInfo? FBackBtnImage = typeof(NBackButton).GetField("_buttonImage", BF);
    static readonly FieldInfo? FConfirmBtnImage = typeof(NConfirmButton).GetField("_buttonImage", BF);
    static readonly FieldInfo? FSkipBtnImage = typeof(NChoiceSelectionSkipButton).GetField("_image", BF);
    static readonly FieldInfo? FAltBtnImage = typeof(NCardRewardAlternativeButton).GetField("_image", BF);

    static readonly FieldInfo? FInvBackBtn = typeof(NMerchantInventory).GetField("_backButton", BF);
    static readonly FieldInfo? FFakeMerchProceed = typeof(NFakeMerchant).GetField("_proceedButton", BF);
    static readonly FieldInfo? FHandConfirmBtn = typeof(NPlayerHand).GetField("_selectModeConfirmButton", BF);
    static readonly FieldInfo? FRewScreenProceed = typeof(NRewardsScreen).GetField("_proceedButton", BF);
    static readonly FieldInfo? FRewScreenButtons = typeof(NRewardsScreen).GetField("_rewardButtons", BF);
    static readonly FieldInfo? FCardRewAltContainer = typeof(NCardRewardSelectionScreen).GetField("_rewardAlternativesContainer", BF);
    static readonly FieldInfo? FChooseCardSkip = typeof(NChooseACardSelectionScreen).GetField("_skipButton", BF);
    static readonly FieldInfo? FChooseBundleSkip = typeof(NChooseABundleSelectionScreen).GetField("_skipButton", BF);
    static readonly FieldInfo? FChooseBundleRow = typeof(NChooseABundleSelectionScreen).GetField("_bundleRow", BF);
    static readonly FieldInfo? FChooseRelicSkip = typeof(NChooseARelicSelection).GetField("_skipButton", BF);
    static readonly FieldInfo? FChooseRelicRow = typeof(NChooseARelicSelection).GetField("_relicRow", BF);
    static readonly FieldInfo? FSimpleConfirm = typeof(NSimpleCardSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FPileConfirm = typeof(NCombatPileCardSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckPreviewConfirm = typeof(NDeckCardSelectScreen).GetField("_previewConfirmButton", BF);
    static readonly FieldInfo? FDeckConfirm = typeof(NDeckCardSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckClose = typeof(NDeckCardSelectScreen).GetField("_closeButton", BF);
    static readonly FieldInfo? FDeckUpgSinglePreviewConfirm = typeof(NDeckUpgradeSelectScreen).GetField("_singlePreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckUpgMultiPreviewConfirm = typeof(NDeckUpgradeSelectScreen).GetField("_multiPreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckUpgConfirm = typeof(NDeckUpgradeSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckUpgClose = typeof(NDeckUpgradeSelectScreen).GetField("_closeButton", BF);
    static readonly FieldInfo? FDeckTrPreviewConfirm = typeof(NDeckTransformSelectScreen).GetField("_previewConfirmButton", BF);
    static readonly FieldInfo? FDeckTrConfirm = typeof(NDeckTransformSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckTrClose = typeof(NDeckTransformSelectScreen).GetField("_closeButton", BF);
    static readonly FieldInfo? FDeckEnchSinglePreviewConfirm = typeof(NDeckEnchantSelectScreen).GetField("_singlePreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckEnchMultiPreviewConfirm = typeof(NDeckEnchantSelectScreen).GetField("_multiPreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckEnchConfirm = typeof(NDeckEnchantSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckEnchClose = typeof(NDeckEnchantSelectScreen).GetField("_closeButton", BF);
    static readonly FieldInfo? FTreasureChestBtn = typeof(NTreasureRoom).GetField("_chestButton", BF);
    static readonly FieldInfo? FTreasureRelicCol = typeof(NTreasureRoom).GetField("_relicCollection", BF);
    static readonly FieldInfo? FCrystalCells = typeof(NCrystalSphereScreen).GetField("_cellContainer", BF);
    static readonly FieldInfo? FMerchCardNode = typeof(NMerchantCard).GetField("_cardNode", BF);
    static readonly FieldInfo? FMerchRelicNode = typeof(NMerchantRelic).GetField("_relicNode", BF);
    static readonly FieldInfo? FMerchPotNode = typeof(NMerchantPotion).GetField("_potionNode", BF);

    sealed class HighlightSlot
    {
        public Panel Box = null!;
        public StyleBoxFlat BoxStyle = null!;
        public PanelContainer Badge = null!;
        public Label BadgeLabel = null!;
        public Control? TrackedControl;
        public string BadgeText = "";
        public float Pad = 6f;
        public Color BaseBorderColor;
        public bool Pulse;

        public bool HasTarget =>
            TrackedControl != null && GodotObject.IsInstanceValid(TrackedControl) && TrackedControl.IsVisibleInTree();

        public void Hide()
        {
            Box.Visible = false;
            Badge.Visible = false;
        }

        public void Clear()
        {
            TrackedControl = null;
            BadgeText = "";
            Hide();
        }
    }

    CanvasLayer? _layer;
    Control? _root;
    HighlightSlot _primary = null!;
    HighlightSlot _target = null!;
    HighlightSlot _secondary = null!;
    Line2D? _arrowLine;
    Polygon2D? _arrowHead;

    // Cached context for automatic async UI-spawn retry locking (e.g. event/shop tweens)
    AdviceResult? _cachedRes;
    Control? _cachedOverlay;
    NPlayerHand? _cachedHand;
    bool _cachedPlayerTurn;
    ulong _lastRetryMs;

    public bool Enabled { get; set; } = true;
    public bool IsAttached => _layer != null && GodotObject.IsInstanceValid(_layer);

    public void Attach(Node host)
    {
        if (IsAttached) return;

        _layer = new CanvasLayer
        {
            Name = "Sts2AiSceneHighlightLayer",
            Layer = 115,
        };
        _root = new Control
        {
            Name = "Sts2AiSceneHighlightRoot",
            MouseFilter = Control.MouseFilterEnum.Ignore,
        };
        _root.SetAnchorsPreset(Control.LayoutPreset.FullRect);
        _layer.AddChild(_root);

        _secondary = CreateSlot(
            borderColor: new Color(0.35f, 0.85f, 1.0f, 0.85f),
            fillColor: new Color(0.35f, 0.85f, 1.0f, 0.07f),
            badgeBg: new Color(0.06f, 0.14f, 0.22f, 0.90f),
            badgeText: new Color(0.70f, 0.94f, 1.0f),
            borderWidth: 2,
            fontSize: 13,
            pulse: false);

        _target = CreateSlot(
            borderColor: new Color(1.0f, 0.45f, 0.28f, 0.95f),
            fillColor: new Color(1.0f, 0.40f, 0.22f, 0.10f),
            badgeBg: new Color(0.24f, 0.06f, 0.04f, 0.92f),
            badgeText: new Color(1.0f, 0.82f, 0.68f),
            borderWidth: 3,
            fontSize: 14,
            pulse: true);

        _primary = CreateSlot(
            borderColor: new Color(1.0f, 0.84f, 0.28f, 0.98f),
            fillColor: new Color(1.0f, 0.84f, 0.28f, 0.11f),
            badgeBg: new Color(0.16f, 0.12f, 0.02f, 0.94f),
            badgeText: new Color(1.0f, 0.92f, 0.55f),
            borderWidth: 4,
            fontSize: 15,
            pulse: true);

        _arrowLine = new Line2D
        {
            Width = 4.0f,
            DefaultColor = new Color(1.0f, 0.82f, 0.30f, 0.85f),
            BeginCapMode = Line2D.LineCapMode.Round,
            EndCapMode = Line2D.LineCapMode.Round,
            JointMode = Line2D.LineJointMode.Round,
            Antialiased = true,
            Visible = false,
            ZIndex = 5,
        };
        _root.AddChild(_arrowLine);

        _arrowHead = new Polygon2D
        {
            Color = new Color(1.0f, 0.82f, 0.30f, 0.95f),
            Visible = false,
            ZIndex = 6,
        };
        _root.AddChild(_arrowHead);

        host.CallDeferred(Node.MethodName.AddChild, _layer);
    }

    HighlightSlot CreateSlot(Color borderColor, Color fillColor, Color badgeBg, Color badgeText, int borderWidth, int fontSize, bool pulse)
    {
        var boxStyle = new StyleBoxFlat
        {
            BgColor = fillColor,
            BorderColor = borderColor,
            BorderWidthLeft = borderWidth,
            BorderWidthRight = borderWidth,
            BorderWidthTop = borderWidth,
            BorderWidthBottom = borderWidth,
            CornerRadiusTopLeft = 10,
            CornerRadiusTopRight = 10,
            CornerRadiusBottomLeft = 10,
            CornerRadiusBottomRight = 10,
        };
        var box = new Panel
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
            Visible = false,
        };
        box.AddThemeStyleboxOverride("panel", boxStyle);
        _root!.AddChild(box);

        var badgeStyle = new StyleBoxFlat
        {
            BgColor = badgeBg,
            BorderColor = borderColor,
            BorderWidthLeft = 2,
            BorderWidthRight = 2,
            BorderWidthTop = 2,
            BorderWidthBottom = 2,
            CornerRadiusTopLeft = 7,
            CornerRadiusTopRight = 7,
            CornerRadiusBottomLeft = 7,
            CornerRadiusBottomRight = 7,
            ContentMarginLeft = 8,
            ContentMarginRight = 8,
            ContentMarginTop = 3,
            ContentMarginBottom = 3,
        };
        var badge = new PanelContainer
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
            Visible = false,
        };
        badge.AddThemeStyleboxOverride("panel", badgeStyle);

        var lbl = new Label
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
        };
        lbl.AddThemeColorOverride("font_color", badgeText);
        lbl.AddThemeFontSizeOverride("font_size", fontSize);
        badge.AddChild(lbl);
        _root!.AddChild(badge);

        return new HighlightSlot
        {
            Box = box,
            BoxStyle = boxStyle,
            Badge = badge,
            BadgeLabel = lbl,
            BaseBorderColor = borderColor,
            Pulse = pulse,
        };
    }

    public void Clear()
    {
        _cachedRes = null;
        _cachedOverlay = null;
        _cachedHand = null;
        if (!IsAttached) return;
        _primary.Clear();
        _target.Clear();
        _secondary.Clear();
        if (_arrowLine != null) _arrowLine.Visible = false;
        if (_arrowHead != null) _arrowHead.Visible = false;
    }

    public void UpdateTargets(AdviceResult? res, Control? topOverlay, NPlayerHand? hand, bool isPlayerTurn)
    {
        _cachedRes = res;
        _cachedOverlay = topOverlay;
        _cachedHand = hand;
        _cachedPlayerTurn = isPlayerTurn;
        _lastRetryMs = Time.GetTicksMsec();
        ResolveAllTargets();
        UpdateFrame();
    }

    void ResolveAllTargets()
    {
        if (!IsAttached) return;
        _primary.Clear();
        _target.Clear();
        _secondary.Clear();
        if (_arrowLine != null) _arrowLine.Visible = false;
        if (_arrowHead != null) _arrowHead.Visible = false;

        if (!Enabled || _cachedRes == null || _cachedRes.Options.Count == 0) return;

        Control? topOverlay = _cachedOverlay != null && GodotObject.IsInstanceValid(_cachedOverlay) ? _cachedOverlay : null;
        NPlayerHand? hand = _cachedHand != null && GodotObject.IsInstanceValid(_cachedHand) ? _cachedHand : null;
        var combatRoom = NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom;
        if (combatRoom != null && topOverlay == null && !_cachedPlayerTurn) return;

        // Skip non-actionable 2P teammate banners at Options[0] so the local player STILL gets their own card/target highlighted!
        static bool IsMateBannerOnly(RankedOption o) =>
            o.EnvActId == -1 && o.Card == null && o.MapPoint == null && o.EventOption == null &&
            o.RestOption == null && o.ShopEntry == null && o.Reward == null && o.Relic == null &&
            !o.IsSkipOrDone && !o.IsReroll && !o.IsChestOpen && o.PotionSlot < 0 && o.BundleIndex < 0 && o.GridX < 0;

        int primaryIdx = 0;
        while (primaryIdx < _cachedRes.Options.Count && IsMateBannerOnly(_cachedRes.Options[primaryIdx]))
            primaryIdx++;
        if (primaryIdx >= _cachedRes.Options.Count) return;

        bool waitingAfterMate = primaryIdx > 0;
        var opt1 = _cachedRes.Options[primaryIdx];
        if (ResolveOptionNode(opt1, topOverlay, hand, combatRoom, out var pCtrl, out float pPad, out string? customBadge))
        {
            _primary.TrackedControl = pCtrl;
            _primary.Pad = pPad;
            if (waitingAfterMate)
            {
                _primary.BadgeText = (opt1.EnvActId == 0 && opt1.IsSkipOrDone)
                    ? E2Ev3Loc.T("⏳ 等队友后结束", "⏳ End After Mate")
                    : E2Ev3Loc.T($"⏳ 你的待出 ({opt1.Prob:P0})", $"⏳ Your Next ({opt1.Prob:P0})");
            }
            else
            {
                _primary.BadgeText = customBadge ?? FormatPrimaryBadge(opt1);
            }
        }

        if (opt1.Target != null && combatRoom != null && topOverlay == null)
        {
            if (ResolveCreatureNode(combatRoom, opt1.Target, out var tCtrl))
            {
                _target.TrackedControl = tCtrl;
                _target.Pad = 8f;
                _target.BadgeText = E2Ev3Loc.T("◎ 目标", "◎ Target");
            }
        }

        // Show subtle #2 runner-up highlight only when it's a genuinely close alternative (>= 18%) on a distinct node
        int secondIdx = primaryIdx + 1;
        if (secondIdx < _cachedRes.Options.Count && !IsMateBannerOnly(_cachedRes.Options[secondIdx]) && _cachedRes.Options[secondIdx].Prob >= 0.18f)
        {
            var opt2 = _cachedRes.Options[secondIdx];
            if (ResolveOptionNode(opt2, topOverlay, hand, combatRoom, out var sCtrl, out float sPad, out _))
            {
                if (sCtrl != null && !ReferenceEquals(sCtrl, _primary.TrackedControl))
                {
                    _secondary.TrackedControl = sCtrl;
                    _secondary.Pad = sPad;
                    _secondary.BadgeText = $"#2 ({opt2.Prob:P0})";
                }
            }
        }
    }

    static string FormatPrimaryBadge(RankedOption opt)
    {
        if (opt.EnvActId == 0 && opt.IsSkipOrDone)
            return E2Ev3Loc.T($"★ 结束回合 ({opt.Prob:P0})", $"★ End Turn ({opt.Prob:P0})");
        if (opt.IsReroll)
            return E2Ev3Loc.T($"★ 重随 ({opt.Prob:P0})", $"★ Reroll ({opt.Prob:P0})");
        if (opt.IsSkipOrDone)
        {
            if (opt.EnvActId == 310 || opt.Label.Contains("确认") || opt.Label.Contains("Confirm"))
                return E2Ev3Loc.T("★ 确认提交", "★ Confirm");
            return opt.Prob > 0f && opt.Prob < 0.999f
                ? E2Ev3Loc.T($"★ 跳过/离开 ({opt.Prob:P0})", $"★ Skip/Leave ({opt.Prob:P0})")
                : E2Ev3Loc.T("★ 跳过/离开", "★ Skip/Leave");
        }
        if (opt.Prob > 0f && opt.Prob < 0.999f)
            return E2Ev3Loc.T($"★ 推荐 {opt.Prob:P0}", $"★ Best {opt.Prob:P0}");
        return E2Ev3Loc.T("★ 推荐", "★ Best");
    }

    public void UpdateFrame()
    {
        if (!IsAttached || _root == null) return;
        if (!Enabled)
        {
            _primary.Hide();
            _target.Hide();
            _secondary.Hide();
            if (_arrowLine != null) _arrowLine.Visible = false;
            if (_arrowHead != null) _arrowHead.Visible = false;
            return;
        }

        // If we have active advice but primary UI node wasn't spawned/visible yet (e.g. event/shop tween), retry every 250ms
        if (_cachedRes != null && _cachedRes.Options.Count > 0 && !_primary.HasTarget)
        {
            ulong nowMs = Time.GetTicksMsec();
            if (nowMs - _lastRetryMs >= 250)
            {
                _lastRetryMs = nowMs;
                ResolveAllTargets();
            }
        }

        Vector2 vpSize = _root.GetViewportRect().Size;
        double t = Time.GetTicksMsec() / 1000.0;
        float pulseAlpha = 0.78f + 0.22f * (float)Math.Sin(t * 4.5);

        Rect2? primaryRect = UpdateSlot(_primary, vpSize, pulseAlpha);
        Rect2? targetRect = UpdateSlot(_target, vpSize, pulseAlpha);
        UpdateSlot(_secondary, vpSize, 1.0f);

        if (_arrowLine != null && _arrowHead != null && primaryRect.HasValue && targetRect.HasValue)
        {
            DrawPointerArrow(primaryRect.Value, targetRect.Value, pulseAlpha);
        }
        else
        {
            if (_arrowLine != null) _arrowLine.Visible = false;
            if (_arrowHead != null) _arrowHead.Visible = false;
        }
    }

    Rect2? UpdateSlot(HighlightSlot slot, Vector2 vpSize, float pulseAlpha)
    {
        if (!slot.HasTarget || slot.TrackedControl == null)
        {
            slot.Hide();
            return null;
        }

        Rect2? rawRect = GetCanvasRect(slot.TrackedControl);
        if (!rawRect.HasValue || rawRect.Value.Size.X < 8f || rawRect.Value.Size.Y < 8f)
        {
            slot.Hide();
            return null;
        }

        Rect2 r = rawRect.Value.Grow(slot.Pad);
        if (r.End.X < 0 || r.End.Y < 0 || r.Position.X > vpSize.X || r.Position.Y > vpSize.Y)
        {
            slot.Hide();
            return null;
        }

        Color bc = slot.BaseBorderColor;
        if (slot.Pulse) bc.A = Math.Clamp(slot.BaseBorderColor.A * pulseAlpha, 0.35f, 1.0f);
        slot.BoxStyle.BorderColor = bc;

        slot.Box.Position = r.Position;
        slot.Box.Size = r.Size;
        slot.Box.Visible = true;

        slot.BadgeLabel.Text = slot.BadgeText;
        slot.Badge.Visible = true;
        Vector2 bSize = slot.Badge.GetCombinedMinimumSize();
        float bx = Math.Clamp(r.Position.X + (r.Size.X - bSize.X) * 0.5f, 8f, Math.Max(8f, vpSize.X - bSize.X - 8f));
        float by = r.Position.Y - bSize.Y - 4f;
        if (by < 8f) by = Math.Min(r.End.Y + 4f, vpSize.Y - bSize.Y - 8f);
        slot.Badge.Position = new Vector2(bx, by);

        return r;
    }

    void DrawPointerArrow(Rect2 fromRect, Rect2 toRect, float pulseAlpha)
    {
        if (_arrowLine == null || _arrowHead == null) return;
        Vector2 start = new(fromRect.Position.X + fromRect.Size.X * 0.5f, fromRect.Position.Y);
        Vector2 end = toRect.GetCenter();
        Vector2 dir = end - start;
        float dist = dir.Length();
        if (dist < 40f)
        {
            _arrowLine.Visible = false;
            _arrowHead.Visible = false;
            return;
        }

        Vector2 unit = dir / dist;
        end -= unit * Math.Min(45f, dist * 0.25f);

        Vector2 mid = (start + end) * 0.5f + new Vector2(0, -Math.Clamp(dist * 0.16f, 24f, 110f));
        const int Segs = 16;
        var pts = new Vector2[Segs + 1];
        for (int i = 0; i <= Segs; i++)
        {
            float u = i / (float)Segs;
            float inv = 1f - u;
            pts[i] = inv * inv * start + 2f * inv * u * mid + u * u * end;
        }

        _arrowLine.DefaultColor = new Color(1.0f, 0.80f, 0.28f, 0.82f * pulseAlpha);
        _arrowLine.Points = pts;
        _arrowLine.Visible = true;

        Vector2 tangent = (pts[Segs] - pts[Segs - 1]).Normalized();
        Vector2 perp = new(-tangent.Y, tangent.X);
        Vector2 tip = end + tangent * 4f;
        Vector2 basePt = tip - tangent * 18f;
        _arrowHead.Color = new Color(1.0f, 0.84f, 0.34f, 0.95f * pulseAlpha);
        _arrowHead.Polygon = new[] { tip, basePt + perp * 9f, basePt - perp * 9f };
        _arrowHead.Visible = true;
    }

    static Rect2? GetCanvasRect(Control c)
    {
        try
        {
            Vector2 sz = c.Size;
            if (sz.X <= 1f || sz.Y <= 1f) return null;
            Transform2D xf = c.GetGlobalTransformWithCanvas();
            Vector2 p0 = xf * Vector2.Zero;
            Vector2 p1 = xf * new Vector2(sz.X, 0);
            Vector2 p2 = xf * sz;
            Vector2 p3 = xf * new Vector2(0, sz.Y);
            float minX = Math.Min(Math.Min(p0.X, p1.X), Math.Min(p2.X, p3.X));
            float minY = Math.Min(Math.Min(p0.Y, p1.Y), Math.Min(p2.Y, p3.Y));
            float maxX = Math.Max(Math.Max(p0.X, p1.X), Math.Max(p2.X, p3.X));
            float maxY = Math.Max(Math.Max(p0.Y, p1.Y), Math.Max(p2.Y, p3.Y));
            return new Rect2(minX, minY, maxX - minX, maxY - minY);
        }
        catch { return null; }
    }

    static Control? PickSized(params Control?[] candidates)
    {
        foreach (var c in candidates)
        {
            if (c != null && GodotObject.IsInstanceValid(c) && c.IsVisibleInTree() && c.Size.X > 10f && c.Size.Y > 10f)
                return c;
        }
        foreach (var c in candidates)
        {
            if (c != null && GodotObject.IsInstanceValid(c) && c.IsVisibleInTree())
                return c;
        }
        return null;
    }

    static Control? PickButtonBounds(Control? btn)
    {
        if (btn == null || !GodotObject.IsInstanceValid(btn) || !btn.IsVisibleInTree()) return null;
        if (btn is NProceedButton) return PickSized(FProceedBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NBackButton) return PickSized(FBackBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NConfirmButton) return PickSized(FConfirmBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NChoiceSelectionSkipButton) return PickSized(FSkipBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NCardRewardAlternativeButton) return PickSized(FAltBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NEventOptionButton) return PickSized(FEventBtnImage?.GetValue(btn) as Control, btn);
        if (btn is NRestSiteButton) return PickSized(FRestBtnVisuals?.GetValue(btn) as Control, btn);
        return btn;
    }

    static Control? PickCardBounds(NCardHolder holder)
    {
        try { return PickSized(holder.Hitbox, holder.CardNode, holder); }
        catch { return holder; }
    }

    static Control? PickMerchantSlotBounds(NMerchantSlot slot)
    {
        try
        {
            Control? innerVisual = slot switch
            {
                NMerchantCard mc => FMerchCardNode?.GetValue(mc) as Control,
                NMerchantRelic mr => FMerchRelicNode?.GetValue(mr) as Control,
                NMerchantPotion mp => FMerchPotNode?.GetValue(mp) as Control,
                _ => null,
            };
            // Hitbox is the exact clickable bounding box used by STS2 mouse hover/click; fall back to inner visual / Visual / slot.
            return PickSized(slot.Hitbox, innerVisual, PMerchSlotVisual?.GetValue(slot) as Control, slot);
        }
        catch { return slot; }
    }

    static bool ResolveOptionNode(
        RankedOption opt, Control? topOverlay, NPlayerHand? hand, NCombatRoom? combatRoom,
        out Control? ctrl, out float pad, out string? customBadge)
    {
        ctrl = null;
        pad = 6f;
        customBadge = null;

        // =========================================================================
        // A. Active Overlays (Card Rewards, Selection, Bundles, Rewards, Relic Choice, Crystal Sphere)
        // =========================================================================
        bool overlayUnderMap = opt.MapPoint != null &&
            (topOverlay is NRewardsScreen || E2Ev3ModAdvisor.IsCrystalSphereFinished(topOverlay));
        if (topOverlay != null && !overlayUnderMap)
        {
            // A1. Card Reward / ChooseACard / Grid / Deck / Pile card match
            if (opt.Card != null)
            {
                var holder = FindCardHolderInTree(topOverlay, opt.Card);
                if (holder != null)
                {
                    ctrl = PickCardBounds(holder);
                    pad = 6f;
                    return ctrl != null;
                }
            }

            // A2. ScrollBoxes Bundle match
            if (opt.BundleIndex >= 0 && topOverlay is NChooseABundleSelectionScreen bundleScr)
            {
                Node searchRoot = (FChooseBundleRow?.GetValue(bundleScr) as Node) ?? bundleScr;
                var bundles = new List<NCardBundle>();
                CollectDescendants(searchRoot, bundles);
                if (opt.BundleIndex < bundles.Count)
                {
                    var b = bundles[opt.BundleIndex];
                    ctrl = PickSized(b.Hitbox, b);
                    pad = 8f;
                    return ctrl != null;
                }
            }

            // A3. Card Reward Reroll (Driftwood) or Skip / Singing Bowl / Pael's Wing
            if (topOverlay is NCardRewardSelectionScreen rewCardScr && (opt.IsReroll || opt.IsSkipOrDone))
            {
                Node altRoot = (FCardRewAltContainer?.GetValue(rewCardScr) as Node) ?? rewCardScr;
                var altBtns = new List<NCardRewardAlternativeButton>();
                CollectDescendants(altRoot, altBtns);
                NCardRewardAlternativeButton? picked = null;
                for (int bi = 0; bi < altBtns.Count; bi++)
                {
                    var ab = altBtns[bi];
                    if (!ab.IsVisibleInTree()) continue;
                    bool isRerollBtn = E2Ev3ModAdvisor.IsRerollAltButton(rewCardScr, ab, bi);
                    if (opt.IsReroll && isRerollBtn) { picked = ab; break; }
                    if (!opt.IsReroll && !isRerollBtn) { picked = ab; break; }
                }
                picked ??= altBtns.FirstOrDefault(b => b.IsVisibleInTree());
                if (picked != null)
                {
                    ctrl = PickButtonBounds(picked);
                    pad = 6f;
                    return ctrl != null;
                }
            }

            // A4. Rewards Screen (Gold / Relic / Card / Potion buttons + Proceed/Skip)
            if (topOverlay is NRewardsScreen rewScr)
            {
                if (opt.IsSkipOrDone && opt.Reward == null)
                {
                    var pBtn = FRewScreenProceed?.GetValue(rewScr) as Control;
                    ctrl = PickButtonBounds(pBtn);
                    pad = 6f;
                    customBadge = E2Ev3Loc.T("★ 继续/跳过", "★ Proceed");
                    return ctrl != null;
                }
                if (opt.PotionSlot >= 0)
                {
                    var ph = FindPotionHolder(opt.PotionSlot);
                    if (ph != null)
                    {
                        ctrl = ph;
                        pad = 5f;
                        customBadge = E2Ev3Loc.T("★ 先丢弃此药水", "★ Drop First");
                        return true;
                    }
                }
                if (opt.Reward != null)
                {
                    var rBtns = new List<NRewardButton>();
                    if (FRewScreenButtons?.GetValue(rewScr) is IEnumerable list)
                    {
                        foreach (var item in list)
                            if (item is NRewardButton rb && GodotObject.IsInstanceValid(rb)) rBtns.Add(rb);
                    }
                    if (rBtns.Count == 0) CollectDescendants(rewScr, rBtns);
                    var match = rBtns.FirstOrDefault(b => b.IsVisibleInTree() && ReferenceEquals(b.Reward, opt.Reward))
                        ?? rBtns.FirstOrDefault(b => b.IsVisibleInTree() && b.Reward?.GetType() == opt.Reward.GetType());
                    if (match != null)
                    {
                        ctrl = match;
                        pad = 5f;
                        return true;
                    }
                }
            }

            // A5. Multi-Relic Selection overlay (NChooseARelicSelection)
            if (topOverlay is NChooseARelicSelection relScr)
            {
                if (opt.IsSkipOrDone)
                {
                    ctrl = PickButtonBounds(FChooseRelicSkip?.GetValue(relScr) as Control);
                    pad = 6f;
                    return ctrl != null;
                }
                if (opt.Relic != null)
                {
                    Node rowRoot = (FChooseRelicRow?.GetValue(relScr) as Node) ?? relScr;
                    var holder = FindDescendant<NRelicBasicHolder>(rowRoot, h =>
                        h.IsVisibleInTree() && (ReferenceEquals(h.Relic?.Model, opt.Relic) || h.Relic?.Model?.Id.Entry == opt.Relic.Id.Entry));
                    if (holder != null)
                    {
                        ctrl = PickSized(holder, holder.Relic);
                        pad = 8f;
                        return ctrl != null;
                    }
                    var relicNode = FindDescendant<NRelic>(rowRoot, r =>
                        r.IsVisibleInTree() && (ReferenceEquals(r.Model, opt.Relic) || r.Model?.Id.Entry == opt.Relic.Id.Entry));
                    if (relicNode != null)
                    {
                        ctrl = relicNode;
                        pad = 8f;
                        return true;
                    }
                }
            }

            // A6. Crystal Sphere cell highlight
            if (topOverlay is NCrystalSphereScreen csScr && opt.GridX >= 0 && opt.GridY >= 0)
            {
                Node cellRoot = (FCrystalCells?.GetValue(csScr) as Node) ?? csScr;
                var cell = FindDescendant<NCrystalSphereCell>(cellRoot, c =>
                    c.IsVisibleInTree() && c.Entity != null && c.Entity.X == opt.GridX && c.Entity.Y == opt.GridY);
                if (cell != null)
                {
                    ctrl = cell;
                    pad = 4f;
                    customBadge = E2Ev3Loc.T("★ 3×3 占卜中心", "★ 3×3 Center");
                    return true;
                }
            }

            // A7. Generic Skip / Confirm / Close button on any selection overlay
            if (opt.IsSkipOrDone)
            {
                bool isConfirm = opt.EnvActId == 310 || opt.Label.Contains("确认") || opt.Label.Contains("Confirm");
                Control? skipOrDone = topOverlay switch
                {
                    NChooseACardSelectionScreen c => FChooseCardSkip?.GetValue(c) as Control,
                    NChooseABundleSelectionScreen b => FChooseBundleSkip?.GetValue(b) as Control,
                    NSimpleCardSelectScreen s => FSimpleConfirm?.GetValue(s) as Control,
                    NCombatPileCardSelectScreen p => FPileConfirm?.GetValue(p) as Control,
                    NDeckCardSelectScreen d => isConfirm
                        ? PickVisibleBtn(FDeckPreviewConfirm?.GetValue(d) as Control, FDeckConfirm?.GetValue(d) as Control, FDeckClose?.GetValue(d) as Control)
                        : PickVisibleBtn(FDeckClose?.GetValue(d) as Control, FDeckConfirm?.GetValue(d) as Control),
                    NDeckTransformSelectScreen dt => isConfirm
                        ? PickVisibleBtn(FDeckTrPreviewConfirm?.GetValue(dt) as Control, FDeckTrConfirm?.GetValue(dt) as Control, FDeckTrClose?.GetValue(dt) as Control)
                        : PickVisibleBtn(FDeckTrClose?.GetValue(dt) as Control, FDeckTrConfirm?.GetValue(dt) as Control),
                    NDeckEnchantSelectScreen de => isConfirm
                        ? PickVisibleBtn(FDeckEnchSinglePreviewConfirm?.GetValue(de) as Control, FDeckEnchMultiPreviewConfirm?.GetValue(de) as Control, FDeckEnchConfirm?.GetValue(de) as Control, FDeckEnchClose?.GetValue(de) as Control)
                        : PickVisibleBtn(FDeckEnchClose?.GetValue(de) as Control, FDeckEnchConfirm?.GetValue(de) as Control),
                    NDeckUpgradeSelectScreen du => isConfirm
                        ? PickVisibleBtn(FDeckUpgSinglePreviewConfirm?.GetValue(du) as Control, FDeckUpgMultiPreviewConfirm?.GetValue(du) as Control, FDeckUpgConfirm?.GetValue(du) as Control, FDeckUpgClose?.GetValue(du) as Control)
                        : PickVisibleBtn(FDeckUpgClose?.GetValue(du) as Control, FDeckUpgConfirm?.GetValue(du) as Control),
                    _ => FindDescendant<NChoiceSelectionSkipButton>(topOverlay, x => x.IsVisibleInTree()) as Control
                         ?? FindDescendant<NConfirmButton>(topOverlay, x => x.IsVisibleInTree()) as Control
                         ?? FindDescendant<NProceedButton>(topOverlay, x => x.IsVisibleInTree()) as Control
                         ?? FindDescendant<NBackButton>(topOverlay, x => x.IsVisibleInTree()),
                };
                ctrl = PickButtonBounds(skipOrDone);
                pad = 6f;
                return ctrl != null;
            }

            return false;
        }

        // =========================================================================
        // B. Map Screen
        // =========================================================================
        if (NMapScreen.Instance is { IsOpen: true } mapScr)
        {
            if (opt.MapPoint != null)
            {
                var mpNode = FindMapPointNode(mapScr, opt.MapPoint);
                if (mpNode != null)
                {
                    ctrl = mpNode;
                    pad = 8f;
                    if (opt.Label.Contains("飞鞋") || opt.Label.Contains("Wing Boots"))
                        customBadge = E2Ev3Loc.T($"★ 飞鞋 ({opt.Prob:P0})", $"★ Wing Boots ({opt.Prob:P0})");
                    return true;
                }
            }
            if (opt.PotionSlot >= 0)
            {
                var ph = FindPotionHolder(opt.PotionSlot);
                if (ph != null) { ctrl = ph; pad = 5f; return true; }
            }
            return false;
        }

        // =========================================================================
        // C. Active Combat (Hand cards, Hand-select Confirm, End Turn, Potions)
        // =========================================================================
        if (combatRoom != null)
        {
            if (hand != null && hand.IsInCardSelection && opt.IsSkipOrDone)
            {
                var cBtn = FHandConfirmBtn?.GetValue(hand) as Control;
                ctrl = PickButtonBounds(cBtn);
                pad = 6f;
                customBadge = E2Ev3Loc.T("★ 确认完成", "★ Confirm");
                return ctrl != null;
            }

            if (opt.Card != null && hand != null)
            {
                NCardHolder? holder = null;
                try { holder = hand.GetCardHolder(opt.Card); } catch { }
                holder ??= FindCardHolderInTree(hand, opt.Card);
                if (holder != null)
                {
                    ctrl = PickCardBounds(holder);
                    pad = 5f;
                    return ctrl != null;
                }
            }

            if (opt.EnvActId == 0 && opt.IsSkipOrDone)
            {
                try
                {
                    var endBtn = combatRoom.Ui?.EndTurnButton;
                    if (endBtn != null && GodotObject.IsInstanceValid(endBtn))
                    {
                        ctrl = PickButtonBounds(endBtn);
                        pad = 6f;
                        return ctrl != null;
                    }
                }
                catch { }
            }

            if (opt.PotionSlot >= 0)
            {
                var ph = FindPotionHolder(opt.PotionSlot);
                if (ph != null) { ctrl = ph; pad = 5f; return true; }
            }
            return false;
        }

        // =========================================================================
        // D. Regular Shop (NMerchantRoom)
        // =========================================================================
        if (NMerchantRoom.Instance is { } shopRoom && GodotObject.IsInstanceValid(shopRoom) && shopRoom.IsVisibleInTree())
        {
            var inv = shopRoom.Inventory;
            bool invOpen = inv != null && GodotObject.IsInstanceValid(inv) && inv.IsOpen;

            if (opt.PotionSlot >= 0)
            {
                var ph = FindPotionHolder(opt.PotionSlot);
                if (ph != null) { ctrl = ph; pad = 5f; return true; }
            }

            if (opt.EnvActId == 141 || opt.IsSkipOrDone)
            {
                if (invOpen && inv != null)
                {
                    var backBtn = FInvBackBtn?.GetValue(inv) as Control;
                    ctrl = PickButtonBounds(backBtn);
                    pad = 6f;
                    customBadge = E2Ev3Loc.T($"★ 关闭货架离开 ({opt.Prob:P0})", $"★ Close & Leave ({opt.Prob:P0})");
                    return ctrl != null;
                }
                ctrl = PickButtonBounds(shopRoom.ProceedButton);
                pad = 6f;
                customBadge = E2Ev3Loc.T($"★ 离开商店 ({opt.Prob:P0})", $"★ Leave Shop ({opt.Prob:P0})");
                return ctrl != null;
            }

            if (opt.ShopEntry != null)
            {
                if (!invOpen)
                {
                    ctrl = PickButtonBounds(shopRoom.MerchantButton);
                    pad = 8f;
                    customBadge = E2Ev3Loc.T("★ 打开商店购买", "★ Open Shop");
                    return ctrl != null;
                }
                if (inv != null)
                {
                    var slot = FindDescendant<NMerchantSlot>(inv, s =>
                        s.IsVisibleInTree() && ReferenceEquals(s.Entry, opt.ShopEntry));
                    if (slot != null)
                    {
                        ctrl = PickMerchantSlotBounds(slot);
                        pad = 6f;
                        return ctrl != null;
                    }
                }
            }
            return false;
        }

        // =========================================================================
        // E. Fake Shop (NFakeMerchant inside NEventRoom)
        // =========================================================================
        if (NEventRoom.Instance?.CustomEventNode is NFakeMerchant fmRoom && GodotObject.IsInstanceValid(fmRoom) && fmRoom.IsVisibleInTree())
        {
            var inv = fmRoom.Inventory;
            bool invOpen = inv != null && GodotObject.IsInstanceValid(inv) && inv.IsOpen;

            if (opt.PotionSlot >= 0)
            {
                var ph = FindPotionHolder(opt.PotionSlot);
                if (ph != null) { ctrl = ph; pad = 5f; return true; }
            }

            if (opt.EnvActId == 141 || opt.IsSkipOrDone)
            {
                if (invOpen && inv != null)
                {
                    ctrl = PickButtonBounds(FInvBackBtn?.GetValue(inv) as Control);
                    pad = 6f;
                    customBadge = E2Ev3Loc.T($"★ 关闭离开 ({opt.Prob:P0})", $"★ Close & Leave ({opt.Prob:P0})");
                    return ctrl != null;
                }
                ctrl = PickButtonBounds(FFakeMerchProceed?.GetValue(fmRoom) as Control);
                pad = 6f;
                customBadge = E2Ev3Loc.T($"★ 离开假商店 ({opt.Prob:P0})", $"★ Leave ({opt.Prob:P0})");
                return ctrl != null;
            }

            if (opt.ShopEntry != null)
            {
                if (!invOpen)
                {
                    ctrl = PickButtonBounds(fmRoom.MerchantButton);
                    pad = 8f;
                    customBadge = E2Ev3Loc.T("★ 打开假商店", "★ Open Shop");
                    return ctrl != null;
                }
                if (inv != null)
                {
                    var slot = FindDescendant<NMerchantSlot>(inv, s =>
                        s.IsVisibleInTree() && ReferenceEquals(s.Entry, opt.ShopEntry));
                    if (slot != null)
                    {
                        ctrl = PickMerchantSlotBounds(slot);
                        pad = 6f;
                        return ctrl != null;
                    }
                }
            }
            return false;
        }

        // =========================================================================
        // F. Rest Site (Options + Leave)
        // =========================================================================
        if (NRestSiteRoom.Instance is { } restRoom && GodotObject.IsInstanceValid(restRoom) && restRoom.IsVisibleInTree())
        {
            if (opt.EnvActId == 124 || opt.IsSkipOrDone)
            {
                ctrl = PickButtonBounds(restRoom.ProceedButton);
                pad = 6f;
                customBadge = E2Ev3Loc.T($"★ 离开篝火 ({opt.Prob:P0})", $"★ Leave ({opt.Prob:P0})");
                return ctrl != null;
            }
            if (opt.RestOption != null)
            {
                var btn = FindDescendant<NRestSiteButton>(restRoom, b =>
                    b.IsVisibleInTree() && (ReferenceEquals(b.Option, opt.RestOption) || b.Option?.GetType() == opt.RestOption.GetType()));
                if (btn != null)
                {
                    ctrl = PickButtonBounds(btn);
                    pad = 6f;
                    return ctrl != null;
                }
            }
            return false;
        }

        // =========================================================================
        // G. Event / Ancient Room (Option buttons + Proceed)
        // =========================================================================
        if (NEventRoom.Instance is { } evRoom && GodotObject.IsInstanceValid(evRoom) && evRoom.IsVisibleInTree())
        {
            var btns = new List<NEventOptionButton>();
            try
            {
                if (evRoom.Layout?.OptionButtons != null)
                {
                    foreach (var b in evRoom.Layout.OptionButtons)
                        if (b != null && GodotObject.IsInstanceValid(b) && b.IsVisibleInTree()) btns.Add(b);
                }
            }
            catch { }
            if (btns.Count == 0) CollectDescendants(evRoom, btns);
            btns = btns.Where(b => GodotObject.IsInstanceValid(b) && b.IsVisibleInTree()).ToList();

            NEventOptionButton? matched = null;
            if (opt.EventOption != null)
            {
                matched = btns.FirstOrDefault(b => ReferenceEquals(b.Option, opt.EventOption))
                    ?? btns.FirstOrDefault(b => !string.IsNullOrEmpty(opt.EventOption.TextKey) && b.Option?.TextKey == opt.EventOption.TextKey);
            }
            if (matched == null && opt.EnvActId >= 119)
            {
                int idx = opt.EnvActId - 119;
                matched = btns.FirstOrDefault(b => PEventBtnIndex?.GetValue(b) is int bi && bi == idx)
                    ?? (idx >= 0 && idx < btns.Count ? btns[idx] : null);
            }
            if (matched != null)
            {
                ctrl = PickButtonBounds(matched);
                pad = 4f;
                return ctrl != null;
            }
            return false;
        }

        // =========================================================================
        // H. Treasure Room (Chest open + Relic choice + Proceed/Skip)
        // =========================================================================
        var trRoom = NGame.Instance != null ? FindDescendant<NTreasureRoom>(NGame.Instance, t => t.IsVisibleInTree()) : null;
        if (trRoom != null && GodotObject.IsInstanceValid(trRoom))
        {
            if (opt.IsChestOpen)
            {
                var chestBtn = FTreasureChestBtn?.GetValue(trRoom) as Control;
                ctrl = PickButtonBounds(chestBtn);
                pad = 8f;
                customBadge = E2Ev3Loc.T("★ 打开宝箱", "★ Open Chest");
                return ctrl != null;
            }
            if (opt.IsSkipOrDone)
            {
                ctrl = PickButtonBounds(trRoom.ProceedButton);
                pad = 6f;
                return ctrl != null;
            }
            if (opt.Relic != null)
            {
                var relCol = FTreasureRelicCol?.GetValue(trRoom) as NTreasureRoomRelicCollection;
                if (relCol?.HoldersInUse != null)
                {
                    var holder = relCol.HoldersInUse.FirstOrDefault(h =>
                        GodotObject.IsInstanceValid(h) && h.IsVisibleInTree() &&
                        (ReferenceEquals(h.Relic?.Model, opt.Relic) || h.Relic?.Model?.Id.Entry == opt.Relic.Id.Entry));
                    if (holder != null)
                    {
                        ctrl = PickSized(holder, holder.Relic);
                        pad = 8f;
                        return ctrl != null;
                    }
                }
            }
            return false;
        }

        // Fallback potion slot if any
        if (opt.PotionSlot >= 0)
        {
            var ph = FindPotionHolder(opt.PotionSlot);
            if (ph != null) { ctrl = ph; pad = 5f; return true; }
        }

        return false;
    }

    static Control? PickVisibleBtn(params Control?[] btns)
    {
        foreach (var b in btns)
            if (b != null && GodotObject.IsInstanceValid(b) && b.IsVisibleInTree() &&
                (b is not NClickableControl cc || cc.IsEnabled))
                return b;
        foreach (var b in btns)
            if (b != null && GodotObject.IsInstanceValid(b) && b.IsVisibleInTree()) return b;
        return null;
    }

    static bool ResolveCreatureNode(NCombatRoom combatRoom, Creature target, out Control? ctrl)
    {
        ctrl = null;
        try
        {
            var cn = combatRoom.GetCreatureNode(target);
            if (cn == null || !GodotObject.IsInstanceValid(cn)) return false;
            ctrl = PickSized(cn.Hitbox, cn);
            return ctrl != null;
        }
        catch { return false; }
    }

    static NCardHolder? FindCardHolderInTree(Node root, CardModel target)
    {
        NCardHolder? fallback = null;
        var stack = new Stack<Node>();
        stack.Push(root);
        while (stack.Count > 0)
        {
            var n = stack.Pop();
            if (!GodotObject.IsInstanceValid(n)) continue;
            if (n is NCardHolder h && h.IsVisibleInTree())
            {
                CardModel? cm = null;
                try { cm = h.CardModel; } catch { }
                if (ReferenceEquals(cm, target)) return h;
                if (fallback == null && cm != null && cm.Id.Entry == target.Id.Entry && cm.IsUpgraded == target.IsUpgraded)
                    fallback = h;
            }
            int cnt = n.GetChildCount();
            for (int i = 0; i < cnt; i++) stack.Push(n.GetChild(i));
        }
        return fallback;
    }

    static NMapPoint? FindMapPointNode(Node mapRoot, MapPoint target)
    {
        return FindDescendant<NMapPoint>(mapRoot, mp =>
        {
            if (!mp.IsVisibleInTree()) return false;
            var pt = PMapPoint?.GetValue(mp) as MapPoint;
            if (pt == null) return false;
            return ReferenceEquals(pt, target) || (pt.coord.col == target.coord.col && pt.coord.row == target.coord.row);
        });
    }

    static NPotionHolder? FindPotionHolder(int slotIndex)
    {
        var root = (Node?)NGame.Instance;
        if (root == null) return null;
        var container = FindDescendant<NPotionContainer>(root, c => c.IsVisibleInTree());
        if (container == null) return null;
        try
        {
            if (container.Holders != null && slotIndex >= 0 && slotIndex < container.Holders.Count)
                return container.Holders[slotIndex];
        }
        catch { }
        var holders = new List<NPotionHolder>();
        CollectDescendants(container, holders);
        return slotIndex >= 0 && slotIndex < holders.Count ? holders[slotIndex] : null;
    }

    static T? FindDescendant<T>(Node root, Func<T, bool> predicate) where T : Node
    {
        var stack = new Stack<Node>();
        stack.Push(root);
        while (stack.Count > 0)
        {
            var n = stack.Pop();
            if (!GodotObject.IsInstanceValid(n)) continue;
            if (n is T typed && predicate(typed)) return typed;
            int cnt = n.GetChildCount();
            for (int i = 0; i < cnt; i++) stack.Push(n.GetChild(i));
        }
        return null;
    }

    static void CollectDescendants<T>(Node root, List<T> results) where T : Node
    {
        int cnt = root.GetChildCount();
        for (int i = 0; i < cnt; i++)
        {
            var ch = root.GetChild(i);
            if (!GodotObject.IsInstanceValid(ch)) continue;
            if (ch is T typed) results.Add(typed);
            CollectDescendants(ch, results);
        }
    }
}
