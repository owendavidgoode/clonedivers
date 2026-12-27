using System.Diagnostics;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Automation.Peers;
using Avalonia.Automation.Provider;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace Clonedivers.Ui;

using Application = Avalonia.Application;
using Brushes = Avalonia.Media.Brushes;
using Button = Avalonia.Controls.Button;
using CheckBox = Avalonia.Controls.CheckBox;
using Control = Avalonia.Controls.Control;
using Cursor = Avalonia.Input.Cursor;
using FontFamily = Avalonia.Media.FontFamily;
using Grid = Avalonia.Controls.Grid;
using HorizontalAlignment = Avalonia.Layout.HorizontalAlignment;
using Image = Avalonia.Controls.Image;
using KeyEventArgs = Avalonia.Input.KeyEventArgs;
using Orientation = Avalonia.Layout.Orientation;
using ProgressBar = Avalonia.Controls.ProgressBar;
using Size = Avalonia.Size;
using TextBox = Avalonia.Controls.TextBox;
using ToolTip = Avalonia.Controls.ToolTip;

internal interface ISessionReportSettings
{
    bool ShareSessionReports { get; set; }
    bool ShareSquadPresence { get; set; }
}

/// <summary>Unified modern Star Wars holoterminal launcher window shared across Windows and Linux.</summary>
public sealed class ForgeShellWindow : Window
{
    public static IReadOnlyDictionary<string, string> CustomizeTierDescriptions { get; } = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
    {
        [PerformanceTierAdvisor.Ultra] = "Full (Ultra)",
        [PerformanceTierAdvisor.High] = "High (Streamed)",
        [PerformanceTierAdvisor.Balanced] = "1024px (Medium)",
        [PerformanceTierAdvisor.Low512] = "512px (Low / Deck)",
        [PerformanceTierAdvisor.UltraPotato] = "256px + Decimated Meshes (Ultra-Potato)"
    };

    // Keep setup and Customize guidance together; tier selection and manual overrides
    // remain governed by PerformanceTierAdvisor and the existing host actions.
    static readonly IReadOnlyDictionary<string, string> TierMemoryHints = new Dictionary<string, string>
    {
        [PerformanceTierAdvisor.Ultra] = "> 18 GB VRAM · 40+ GB RAM",
        [PerformanceTierAdvisor.High] = "8–18 GB VRAM · Streamed",
        [PerformanceTierAdvisor.Balanced] = "6–8 GB VRAM · 1024px",
        [PerformanceTierAdvisor.Low512] = "4–6 GB VRAM · 512px",
        [PerformanceTierAdvisor.UltraPotato] = "≤ 4 GB / iGPU · 256px"
    };

    readonly IForgeUiHost host;
    bool showingSetup;
    bool showingCustomize;
    ForgeHomeState? shownDrawer;
    ForgeStepDownBannerState? shownStepDown;
    bool showingAdvanced;
    bool showingSettings;
    bool showingWhatsNew;
    bool closingConfirmed, shutdownPending;
    readonly HashSet<string> pendingActions = new(StringComparer.Ordinal);
    bool updatingControls;
    bool wasSessionRunning;
    bool wasGameWindowActive;
    bool minimizeToTrayActive;
    string? hoveredModeId;
    TaskCompletionSource<bool>? pendingConfirm;
    bool enterDown, suppressEnterUntilRelease;
    WriteableBitmap? currentQrBitmap;
    string[]? lastQrRows;
    TrayIcon? trayIcon;
    NativeMenuItem? trayEndSessionItem;
    (string? Root, long Revision)? traySession;

    // Header & contextual non-blocking banners
    readonly TextBlock headerSubtitle = ForgeTheme.Label("HellForge Edition", 12, ForgeTheme.TextSecondary);
    readonly Border headerStatusBadge = new() { CornerRadius = new CornerRadius(999), Padding = new Thickness(11, 4), BorderThickness = new Thickness(1), VerticalAlignment = VerticalAlignment.Center };
    readonly TextBlock headerStatusText = ForgeTheme.Label("Ready", 11.5, ForgeTheme.SuccessText, FontWeight.SemiBold, wrap: false);
    readonly Button muteButton = ForgeTheme.GhostButton("🔊", 12.5, new Thickness(10, 6));
    readonly Button settingsButton = ForgeTheme.GhostButton("Settings", 12, new Thickness(13, 7));

    readonly Border updateBanner = new()
    {
        IsVisible = false,
        Background = ForgeTheme.InfoBg,
        BorderBrush = ForgeTheme.InfoBorder,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 8),
        Margin = new Thickness(28, 0, 28, 8)
    };
    readonly TextBlock updateBannerText = ForgeTheme.Label("", 12.5, ForgeTheme.TextPrimary, FontWeight.Medium);
    readonly Button updateBannerWhatsNew = ForgeTheme.LinkStyleButton("What's New", ForgeTheme.InfoText, 12);
    readonly Button updateBannerAction = ForgeTheme.GhostButton("Update & Restart", 12, new Thickness(12, 5));
    readonly Button updateBannerDismiss = ForgeTheme.LinkStyleButton("Later", ForgeTheme.TextSecondary, 12);

    readonly Border stepDownBanner = new()
    {
        IsVisible = false,
        Background = ForgeTheme.WarningBg,
        BorderBrush = ForgeTheme.WarningBorder,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 8),
        Margin = new Thickness(28, 0, 28, 8)
    };
    readonly TextBlock stepDownBannerText = ForgeTheme.Label("", 12, ForgeTheme.WarningText, FontWeight.Medium);
    readonly Button stepDownAcceptButton = ForgeTheme.GhostButton("Drop Tier", 12, new Thickness(12, 5));
    readonly Button stepDownDismissButton = ForgeTheme.LinkStyleButton("Dismiss", ForgeTheme.TextSecondary, 12);

    readonly Border selfInstallBanner = new()
    {
        IsVisible = false,
        Background = ForgeTheme.BgElevated,
        BorderBrush = ForgeTheme.InfoBorder,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 8),
        Margin = new Thickness(28, 0, 28, 8)
    };
    readonly TextBlock selfInstallBannerText = ForgeTheme.Label("", 12, ForgeTheme.TextPrimary, FontWeight.Medium);
    readonly Button selfInstallAcceptButton = ForgeTheme.GhostButton("Install Shortcuts", 12, new Thickness(12, 5));
    readonly Button selfInstallDismissButton = ForgeTheme.LinkStyleButton("Later", ForgeTheme.TextSecondary, 12);

    // Floating visible UI unhandled-exception error toast (QA Bugfix #4)
    readonly Border unhandledErrorBanner = new()
    {
        IsVisible = false,
        VerticalAlignment = VerticalAlignment.Top,
        Margin = new Thickness(28, 12, 28, 0),
        Background = ForgeTheme.WarningBg,
        BorderBrush = ForgeTheme.Warning,
        BorderThickness = new Thickness(1.5),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 9)
    };
    readonly TextBlock unhandledErrorText = ForgeTheme.Label("", 12.5, ForgeTheme.WarningText, FontWeight.SemiBold);

    // Main content swap
    readonly Control homeView;
    readonly Control setupView;

    // Home view controls (ultra-clean 7 top-level elements)
    readonly Dictionary<string, Border> modeCards = new();
    readonly Dictionary<string, Border> modeTopBars = new();
    readonly Dictionary<string, Button> modeButtons = new();
    readonly Dictionary<string, Border> modeBadges = new();
    readonly Dictionary<string, TextBlock> modeBadgeTexts = new();

    readonly Border customizeStrip = new()
    {
        Background = ForgeTheme.BgSurface,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(16, 10)
    };
    readonly TextBlock customizeSummaryTitle = ForgeTheme.Label("CLONES LOADOUT", 11, ForgeTheme.TextMuted, FontWeight.Bold);
    readonly TextBlock customizeSummaryText = ForgeTheme.Label("", 13, ForgeTheme.TextPrimary, FontWeight.Medium);
    readonly Border customizeSizePill = new() { CornerRadius = new CornerRadius(999), Padding = new Thickness(10, 4), BorderThickness = new Thickness(1), VerticalAlignment = VerticalAlignment.Center };
    readonly TextBlock customizeSizePillText = ForgeTheme.Label("", 11.5, ForgeTheme.SuccessText, FontWeight.SemiBold, wrap: false);
    readonly Button customizeOpenButton = ForgeTheme.GhostButton("Customize ▸", 12.5, new Thickness(14, 7));

    // Live Squad Lobby & 1-Click Match Host + Offline Shareable Squad Loadout Code bar (#3 + v2.9 Feature 2)
    readonly Border squadLobbyStrip = new()
    {
        IsVisible = true,
        Background = ForgeTheme.BgSurface,
        BorderBrush = ForgeTheme.InfoBorder,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(16, 8)
    };
    readonly Border squadDot = new()
    {
        Width = 8,
        Height = 8,
        CornerRadius = new CornerRadius(4),
        Background = ForgeTheme.Success,
        VerticalAlignment = VerticalAlignment.Center
    };
    readonly TextBlock squadHeaderLabel = ForgeTheme.Label("SQUAD ONLINE", 10.5, ForgeTheme.SuccessText, FontWeight.Bold, wrap: false);
    readonly Border squadLobbyCountPill = ForgeTheme.Pill("1 ACTIVE", ForgeTheme.SuccessBg, ForgeTheme.SuccessText, ForgeTheme.SuccessBorder, 9.5);
    readonly TextBlock squadLobbyMembersText = ForgeTheme.Label("", 12.5, ForgeTheme.TextPrimary, FontWeight.Medium, wrap: false);
    readonly Button squadCopyCodeButton = ForgeTheme.GhostButton("Copy Code", 11.5, new Thickness(10, 5));
    readonly Button squadPasteMatchButton = ForgeTheme.GhostButton("Paste & Match", 11.5, new Thickness(10, 5));
    readonly Button squadPickHostButton = ForgeTheme.GhostButton("Pick Host ▾", 11.5, new Thickness(10, 5));
    readonly Button squadMatchHostButton = ForgeTheme.GhostButton("Match Host", 12, new Thickness(13, 6));
    readonly Border squadSyncedPill = ForgeTheme.Pill("SYNCED", ForgeTheme.SuccessBg, ForgeTheme.SuccessText, ForgeTheme.SuccessBorder, 10.5);

    // Fixed-height Status & Progress Deck (never collapses!)
    readonly Border statusDeck = new()
    {
        Background = ForgeTheme.BgSurface,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(12),
        Padding = new Thickness(18, 13),
        MinHeight = 92
    };
    readonly Border statusDeckTopLine = new() { Height = 2, CornerRadius = new CornerRadius(2), Margin = new Thickness(0, 0, 0, 8), Background = ForgeTheme.ClonesBarMuted };
    readonly Border statusDot = new() { Width = 10, Height = 10, CornerRadius = new CornerRadius(5), VerticalAlignment = VerticalAlignment.Center };
    readonly TextBlock statusHeadline = ForgeTheme.Label("Checking HellForge…", 16, ForgeTheme.TextPrimary, FontWeight.Bold);
    readonly TextBlock statusDetail = ForgeTheme.Label("", 12.5, ForgeTheme.TextSecondary);
    readonly TextBlock statusMetrics = ForgeTheme.Label("", 12, ForgeTheme.ClonesAccent, FontWeight.SemiBold, TextAlignment.Right, wrap: false);
    readonly ProgressBar homeProgress = new()
    {
        Height = 7,
        Minimum = 0,
        Maximum = 100,
        CornerRadius = new CornerRadius(4),
        Background = ForgeTheme.BgTrack,
        Foreground = ForgeTheme.ClonesAccent,
        IsVisible = false
    };
    readonly TextBlock toastText = ForgeTheme.Label("", 11.5, ForgeTheme.WarningText, FontWeight.Medium);

    readonly Button heroButton = ForgeTheme.PrimaryButton("LAUNCH CLONEDIVERS", 52, 16);
    readonly Button secondaryButton = ForgeTheme.GhostButton("Locate Existing…", 12.5, new Thickness(16, 12));

    // Footer
    readonly Button steamFooterLink = ForgeTheme.LinkStyleButton("Official online game: Open Helldivers 2 in Steam", ForgeTheme.TextSecondary, 11.5);
    readonly TextBlock versionFooter = ForgeTheme.Label("", 11.5, ForgeTheme.TextMuted, wrap: false);

    // Radically Simplified Customize Slide-Over Drawer
    readonly Grid customizeOverlay = new() { IsVisible = false, Background = ForgeTheme.BgOverlay };
    ScrollViewer? drawerScrollViewer;
    readonly TextBlock drawerTitle = ForgeTheme.Label("Customize Clones", 18, ForgeTheme.TextPrimary, FontWeight.Bold);
    readonly TextBlock drawerSubtitle = ForgeTheme.Label("Auto-tuned for your GPU, with optional overrides below.", 12, ForgeTheme.TextSecondary);

    readonly StackPanel drawerPerfSection = new() { Spacing = 3 };
    readonly TextBlock drawerHardwareText = ForgeTheme.Label("", 11.5, ForgeTheme.InfoText, FontWeight.SemiBold);
    readonly ToggleSwitch autoTierToggle = new() { OnContent = "Auto", OffContent = "Manual" };
    readonly Dictionary<string, Border> tierRows = new();
    readonly Dictionary<string, Border> tierDots = new();
    readonly Dictionary<string, Border> tierRecPills = new();

    // Dynamic Battle Director, Unified Cockpit/Comms/Sidearm Deck & LEGO Star Wars Arcade Controls (#4 + #5b + v2.9 Feature 3)
    readonly StackPanel drawerDirectorSection = new() { Spacing = 3 };
    readonly Dictionary<string, ToggleButton> directorPills = new();
    readonly TextBlock directorDescLabel = ForgeTheme.Label(ForgeDirectorConfig.Options[0].Description, 11, ForgeTheme.InfoText, FontWeight.SemiBold);
    readonly TextBlock directorLiveNoteLabel = ForgeTheme.Label("Writes immediately — host changes apply live in ≤2s, even mid-mission.", 10, ForgeTheme.TextSecondary);
    readonly StackPanel drawerCockpitSection = new() { Spacing = 3 };
    readonly ToggleSwitch tacticalRadioToggle = new() { OnContent = "On", OffContent = "Off" };
    readonly Button testRadioChimeButton = ForgeTheme.GhostButton("🔊 Test Chime", 10.5, new Thickness(9, 3));
    readonly Dictionary<int, ToggleButton> radioVolumePills = new();
    readonly Dictionary<bool, ToggleButton> walkerViewPills = new();
    readonly Dictionary<int, ToggleButton> walkerOpacityPills = new();
    readonly Dictionary<int, ToggleButton> walkerKeyPills = new();
    readonly Dictionary<string, ToggleButton> meleeWeaponPills = new(StringComparer.OrdinalIgnoreCase);
    readonly Border drawerLegoCard = new()
    {
        Background = ForgeTheme.BgElevated,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(9),
        Padding = new Thickness(11, 5)
    };
    readonly ToggleSwitch legoArcadeToggle = new() { OnContent = "On", OffContent = "Off" };

    readonly ActionCardBorder advancedHeaderBorder;
    readonly TextBlock advancedHeaderLabel = ForgeTheme.Label("Advanced ▸", 12.5, ForgeTheme.TextPrimary, FontWeight.Bold, wrap: false);
    readonly TextBlock advancedHeaderHint = ForgeTheme.Label("Enemy Mix · Extras · Host Rules", 11, ForgeTheme.TextSecondary, wrap: false);
    readonly StackPanel advancedBodyPanel = new() { Spacing = 10, IsVisible = false, Margin = new Thickness(0, 4, 0, 0) };

    readonly StackPanel drawerVisualExtrasSection = new() { Spacing = 8 };
    readonly Dictionary<string, ToggleButton> enemyPills = new();
    readonly Dictionary<string, ToggleButton> squidPills = new();
    readonly TextBlock extrasHeaderLabel = ForgeTheme.Label("EXTRAS", 10.5, ForgeTheme.TextMuted, FontWeight.Bold);
    readonly ToggleSwitch deltaToggle = new() { OnContent = "On", OffContent = "Off" };
    readonly Border deltaRow = new();

    // Host Gameplay Controls (#20 + v2.2 Level 12 ULTRAKILL Theater Scale)
    readonly Dictionary<string, ToggleButton> theaterPills = new();
    readonly TextBlock theaterDescLabel = ForgeTheme.Label("Difficulty 12 ('LEVEL 12: CLONE WARS') unlocks a 2.79 km² map, 2–3k hybrid Clone Wars battalions, and delayed corpse cleanup when enabled.", 10.5, ForgeTheme.TextSecondary);
    readonly Dictionary<string, ToggleButton> chaosPills = new();
    readonly Dictionary<string, ToggleButton> seafPills = new();
    readonly Dictionary<string, ToggleButton> warPills = new();
    readonly ToggleSwitch corpseCleanupToggle = new() { OnContent = "On", OffContent = "Off" };

    readonly Border drawerPreviewBox = new()
    {
        Background = ForgeTheme.BgElevated,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(9),
        Padding = new Thickness(11, 6)
    };
    readonly TextBlock drawerPreviewBadge = ForgeTheme.Label("", 12, ForgeTheme.SuccessText, FontWeight.Bold);
    readonly TextBlock drawerPreviewDetail = ForgeTheme.Label("", 11, ForgeTheme.TextSecondary);
    readonly Button drawerApplyButton = ForgeTheme.PrimaryButton("Done", 35, 13.5);

    // Embedded 4-Stage Guided Setup View
    readonly Button setupBackButton = ForgeTheme.GhostButton("← Back to Home", 12, new Thickness(12, 6));
    readonly UniformGrid stepper = new() { Columns = 4 };
    readonly Border[] setupStepPills = new Border[4];
    readonly TextBlock[] setupStepLabels = new TextBlock[4];
    readonly TextBlock setupHeadline = ForgeTheme.Label("", 19, ForgeTheme.TextPrimary, FontWeight.Bold);
    readonly TextBlock setupDetail = ForgeTheme.Label("", 13, ForgeTheme.TextSecondary);

    readonly StackPanel setupStage1Panel = new() { Spacing = 12 };
    readonly Border setupSteamPill = new() { CornerRadius = new CornerRadius(999), Padding = new Thickness(10, 4), BorderThickness = new Thickness(1) };
    readonly TextBlock setupSteamPillText = ForgeTheme.Label("", 12, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false);
    readonly Border setupSpacePill = new() { CornerRadius = new CornerRadius(999), Padding = new Thickness(10, 4), BorderThickness = new Thickness(1) };
    readonly TextBlock setupSpacePillText = ForgeTheme.Label("", 12, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false);
    readonly StackPanel setupDrivesList = new() { Spacing = 8 };
    readonly Dictionary<string, ActionCardBorder> setupDriveCards = new(StringComparer.OrdinalIgnoreCase);
    readonly TextBlock setupFolderDisplay = ForgeTheme.Label("", 12, ForgeTheme.TextSecondary);
    readonly Button setupBrowseCustomButton = ForgeTheme.GhostButton("Custom Folder…", 12, new Thickness(12, 7));
    readonly Button setupUseExistingButton = ForgeTheme.GhostButton("Use Existing Forge…", 12, new Thickness(12, 7));

    readonly StackPanel setupStage2Panel = new() { Spacing = 12 };
    readonly TextBlock[] setupSubstepTexts = new TextBlock[3];
    readonly Border[] setupSubstepDots = new Border[3];
    readonly Border setupQrCard = new()
    {
        IsVisible = false,
        Background = ForgeTheme.BgElevated,
        BorderBrush = ForgeTheme.InfoBorder,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(12),
        Padding = new Thickness(16, 14)
    };
    readonly ScrollViewer setupViewport = new();
    int visibleSetupStep;
    readonly Image setupQrImage = new() { Width = 210, Height = 210, Stretch = Stretch.Uniform };
    readonly Button setupChangeDriveButton = ForgeTheme.LinkStyleButton("← Choose a different drive or folder", ForgeTheme.ClonesAccent, 12);
    readonly Button setupOfficialFallbackButton = ForgeTheme.LinkStyleButton("Having trouble with QR? Open official HellForge setup", ForgeTheme.TextSecondary, 12);

    readonly StackPanel setupStage3Panel = new() { Spacing = 8 };
    readonly Border[] syncStepCards = new Border[5];
    readonly Border[] syncStepBadges = new Border[5];
    readonly TextBlock[] syncStepBadgeTexts = new TextBlock[5];
    readonly TextBlock[] syncStepTitles = new TextBlock[5];
    readonly TextBlock[] syncStepSubtitles = new TextBlock[5];

    readonly StackPanel setupStage4Panel = new() { Spacing = 12 };
    readonly TextBlock setupStep4ModeText = ForgeTheme.Label("", 13.5, ForgeTheme.TextPrimary, FontWeight.SemiBold);
    readonly Dictionary<string, Button> setupStep4TextureButtons = new();
    readonly Border setupStep4ConsentBox = new()
    {
        Background = ForgeTheme.BgElevated,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 11)
    };
    readonly TextBlock setupStep4ConsentText = ForgeTheme.Label("", 12.5, ForgeTheme.TextSecondary);

    readonly Border setupProgressCard = new()
    {
        IsVisible = false,
        Background = ForgeTheme.BgSurface,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(10),
        Padding = new Thickness(14, 11)
    };
    readonly TextBlock setupProgressStage = ForgeTheme.Label("", 13, ForgeTheme.TextPrimary, FontWeight.SemiBold);
    readonly TextBlock setupProgressMetrics = ForgeTheme.Label("", 12, ForgeTheme.ClonesAccent, FontWeight.SemiBold, TextAlignment.Right, wrap: false);
    readonly ProgressBar setupProgressBar = new()
    {
        Height = 7,
        Minimum = 0,
        Maximum = 100,
        CornerRadius = new CornerRadius(4),
        Background = ForgeTheme.BgTrack,
        Foreground = ForgeTheme.ClonesAccent
    };
    readonly Button setupPrimaryButton = ForgeTheme.PrimaryButton("CONTINUE", 48, 15);
    readonly Button setupSkipSyncButton = ForgeTheme.GhostButton("Play Now, Sync Later", 12.5, new Thickness(16, 12));
    readonly Button setupCancelWorkButton = ForgeTheme.GhostButton("Pause Download", 12.5, new Thickness(16, 12));

    // Settings & Diagnostics Modal (#3 Disk Usage, #13 Verify & Repair, #12 Discord Copy Report, #6/#7/#15 toggles)
    readonly Grid settingsOverlay = new() { IsVisible = false, Background = ForgeTheme.BgOverlay };
    readonly TextBlock settingsInstallPath = ForgeTheme.Label("Not configured", 12.5, ForgeTheme.TextPrimary);
    readonly TextBlock settingsDiskUsageText = ForgeTheme.Label("", 12, ForgeTheme.InfoText, FontWeight.SemiBold);
    readonly TextBlock settingsAccountSummary = ForgeTheme.Label("", 12, ForgeTheme.TextSecondary);
    readonly TextBlock settingsUpdateNote = ForgeTheme.Label("", 12, ForgeTheme.InfoText);
    readonly WrapPanel settingsHealthWrap = new() { Orientation = Orientation.Horizontal };
    readonly CheckBox settingsSfxCheck = new() { Content = "UI Sound Effects", FontSize = 12, Foreground = ForgeTheme.TextPrimary };
    readonly CheckBox settingsDiscordCheck = new() { Content = "Discord Rich Presence", FontSize = 12, Foreground = ForgeTheme.TextPrimary };
    readonly CheckBox settingsTrayCheck = new() { Content = "Minimize to tray while playing", FontSize = 12, Foreground = ForgeTheme.TextPrimary };
    readonly TextBox settingsReportBox = new()
    {
        IsReadOnly = true,
        AcceptsReturn = true,
        TextWrapping = TextWrapping.Wrap,
        Height = 96,
        FontFamily = new FontFamily("Consolas, Cascadia Mono, monospace"),
        FontSize = 11,
        Background = ForgeTheme.BgInput,
        Foreground = ForgeTheme.TextSecondary,
        BorderBrush = ForgeTheme.BorderSubtle,
        BorderThickness = new Thickness(1),
        CornerRadius = new CornerRadius(8)
    };
    string latestDiscordReport = "";
    string latestAfterActionReport = "";
    readonly Button settingsCopyAarButton = ForgeTheme.GhostButton("Copy After-Action", 12, new Thickness(13, 7));
    readonly Button settingsCopyReportButton = ForgeTheme.GhostButton("Copy Report", 12, new Thickness(13, 7));
    readonly Button settingsSaveReportButton = ForgeTheme.GhostButton("Save Report…", 12, new Thickness(13, 7));
    readonly Button settingsOpenFolderButton = ForgeTheme.GhostButton("Open Folder", 11.5, new Thickness(9, 5));
    readonly Button settingsLocateButton = ForgeTheme.GhostButton("Locate…", 11.5, new Thickness(9, 5));
    readonly Button settingsManagerButton = ForgeTheme.GhostButton("Open HellForge", 11.5, new Thickness(9, 5));
    readonly Button settingsGuidedSetupButton = ForgeTheme.GhostButton("Guided Setup…", 11.5, new Thickness(9, 5));
    readonly Button settingsCleanCacheButton = ForgeTheme.GhostButton("Clean Cache", 11.5, new Thickness(9, 5));
    readonly Button settingsVerifyRepairButton = ForgeTheme.GhostButton("Verify & Repair", 11.5, new Thickness(10, 5));
    readonly Button settingsSyncAccountButton = ForgeTheme.GhostButton("Sync HD2 Warbonds", 11.5, new Thickness(11, 5));
    readonly Button settingsCheckUpdatesButton = ForgeTheme.GhostButton("Check Updates", 11.5, new Thickness(11, 5));

    // What's New Dark Overlay (#5)
    readonly Grid whatsNewOverlay = new() { IsVisible = false, Background = ForgeTheme.BgOverlay };
    readonly TextBlock whatsNewTitle = ForgeTheme.Label("What's New", 17, ForgeTheme.TextPrimary, FontWeight.Bold);
    readonly TextBlock whatsNewSubtitle = ForgeTheme.Label("Highlights in this Clonedivers release", 12, ForgeTheme.TextSecondary);
    readonly StackPanel whatsNewBulletsPanel = new() { Spacing = 8 };
    readonly Button whatsNewOpenWebButton = ForgeTheme.LinkStyleButton("Full release notes on GitHub ↗", ForgeTheme.InfoText, 12);
    readonly Button whatsNewCloseButton = ForgeTheme.PrimaryButton("Got It", 38, 13.5);
    string? currentWhatsNewUrl;
    int highlightsRequest;

    // Dark Confirm Modal
    readonly Grid confirmOverlay = new() { IsVisible = false, Background = ForgeTheme.BgOverlay };
    readonly TextBlock confirmTitle = ForgeTheme.Label("", 17, ForgeTheme.TextPrimary, FontWeight.Bold);
    readonly TextBlock confirmBody = ForgeTheme.Label("", 13.5, ForgeTheme.TextSecondary);
    readonly Button confirmCancelButton = ForgeTheme.GhostButton("Cancel", 13, new Thickness(16, 9));
    readonly Button confirmOkButton = ForgeTheme.PrimaryButton("Continue", 38, 13.5);

    internal bool IsErrorToastVisible => unhandledErrorBanner.IsVisible;
    internal string ErrorToastMessage => unhandledErrorText.Text ?? "";
    internal bool IsCustomizeOpen => showingCustomize;
    internal bool IsAdvancedExpanded => showingAdvanced;
    internal bool IsSettingsOpen => showingSettings;
    internal bool IsWhatsNewOpen => showingWhatsNew;
    internal bool IsConfirmOpen => confirmOverlay.IsVisible;
    internal Func<Task<string?>>? ReadClipboardTextAsyncOverride { get; set; }
    internal Func<string, Task>? WriteClipboardTextAsyncOverride { get; set; }

    public ForgeShellWindow(IForgeUiHost host, string? initialOverlay = null)
    {
        this.host = host;
        advancedHeaderBorder = new ActionCardBorder(ToggleAdvancedSectionAsync)
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(9),
            Padding = new Thickness(11, 6),
            Cursor = new Cursor(StandardCursorType.Hand)
        };

        Title = "Clonedivers";
        Icon = ForgeTheme.CreateWindowIcon();
        Width = 900;
        Height = 680;
        MinWidth = 760;
        MinHeight = 420;
        // At 200% a 1080p work area may leave fewer than 500 logical pixels.
        if (Screens.Primary is { Scaling: > 0 } monitor)
            Height = Math.Clamp(monitor.WorkingArea.Height / monitor.Scaling - 48, MinHeight, Height);
        Background = ForgeTheme.BgCanvas;
        Foreground = ForgeTheme.TextPrimary;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;

        homeView = BuildHomeView();
        setupView = BuildSetupView();
        BuildCustomizeOverlay();
        BuildSettingsOverlay();
        BuildWhatsNewOverlay();
        BuildConfirmOverlay();
        BuildUnhandledErrorBanner();

        var shell = new DockPanel { LastChildFill = true };
        var topDock = new StackPanel { Spacing = 0 };
        topDock.Children.Add(BuildHeaderBar());
        topDock.Children.Add(ForgeTheme.HoloAccentLine(margin: new Thickness(28, 0, 28, 8)));
        topDock.Children.Add(BuildUpdateBanner());
        topDock.Children.Add(BuildStepDownBanner());
        topDock.Children.Add(BuildSelfInstallBanner());
        DockPanel.SetDock(topDock, Dock.Top);
        shell.Children.Add(topDock);

        var footerBar = BuildFooterBar();
        DockPanel.SetDock(footerBar, Dock.Bottom);
        shell.Children.Add(footerBar);

        var contentHost = new Grid();
        contentHost.Children.Add(homeView);
        contentHost.Children.Add(setupView);
        shell.Children.Add(contentHost);

        var rootLayers = new Grid();
        rootLayers.Children.Add(shell);
        rootLayers.Children.Add(customizeOverlay);
        rootLayers.Children.Add(settingsOverlay);
        rootLayers.Children.Add(whatsNewOverlay);
        rootLayers.Children.Add(confirmOverlay);
        rootLayers.Children.Add(unhandledErrorBanner);
        Content = rootLayers;
        BindModalFocus(shell);

        // QA Bugfix #3: Keyboard shortcuts (Tunnel so Escape & Enter work reliably regardless of child focus)
        AddHandler(InputElement.KeyDownEvent, OnWindowKeyDown, RoutingStrategies.Tunnel);
        AddHandler(InputElement.KeyUpEvent, (_, e) =>
        {
            if (e.Key == Key.Enter) enterDown = suppressEnterUntilRelease = false;
        }, RoutingStrategies.Tunnel, handledEventsToo: true);
        Deactivated += (_, _) => enterDown = suppressEnterUntilRelease = false;

        host.AttachUiCallbacks(
            confirmAsync: req => IsVisible ? ShowConfirmOverlayAsync(req) : Task.FromResult(false),
            pickFolderAsync: PickFolderAsync,
            saveFileAsync: SaveFileAsync,
            taskbarProgress: p => Dispatcher.UIThread.Post(() => WindowsTaskbar.SetProgress(this, p)),
            requestAttention: () => Dispatcher.UIThread.Post(HandleAttentionRequest));

        if (host is IForgePreferenceFeedback feedback)
        {
            void Warn() => ShowErrorToast("This change is active now, but could not be saved for the next launch.");
            feedback.PreferenceSaveFailed += Warn;
            Closed += (_, _) => feedback.PreferenceSaveFailed -= Warn;
        }
        host.StateChanged += () => Dispatcher.UIThread.Post(RefreshAll);
        host.SetupVisibilityChanged += show => Dispatcher.UIThread.Post(() =>
        {
            showingSetup = show && host.SupportsEmbeddedSetup;
            if (showingSetup) { showingCustomize = false; showingSettings = false; showingWhatsNew = false; }
            RefreshAll();
        });

        PropertyChanged += (_, e) =>
        {
            if (e.Property == WindowStateProperty && WindowState == WindowState.Minimized && minimizeToTrayActive && wasSessionRunning && trayIcon != null)
            {
                Dispatcher.UIThread.Post(() =>
                {
                    if (!shutdownPending && !closingConfirmed && WindowState == WindowState.Minimized &&
                        host.GetHomeState() is { IsSessionRunning: true, MinimizeToTray: true })
                        HideToTray();
                });
            }
        };

        // Avalonia raises Opened again after Hide/Show. A tray restore must
        // not reopen startup overlays or run host setup a second time.
        bool firstOpen = true;
        Opened += async (_, _) =>
        {
            WindowsTaskbar.ApplyDarkTitleBar(this);
            InitializeTrayIconIfSupported();
            if (!firstOpen) { RefreshAll(); return; }
            firstOpen = false;
            if (initialOverlay == "setup" && host.SupportsEmbeddedSetup) showingSetup = true;
            else if (initialOverlay == "customize") { showingCustomize = true; showingAdvanced = false; }
            else if (initialOverlay == "customize-advanced")
            {
                showingCustomize = true;
                showingAdvanced = true;
                RefreshAll();
                Dispatcher.UIThread.Post(() => drawerScrollViewer?.ScrollToEnd(), DispatcherPriority.Loaded);
            }
            else if (initialOverlay == "settings") _ = OpenSettingsAsync();
            else if (initialOverlay == "whats-new") { _ = OpenWhatsNewAsync(AppInfo.Version); }
            RefreshAll();
            await host.InitializeAsync();
            RefreshAll();
        };

        Closing += async (_, e) => await HandleClosingCoreAsync(() => e.Cancel = true, Close);

        Closed += (_, _) =>
        {
            ClearSetupQr();
            DisposeTrayIcon();
        };

        RefreshAll();
    }

    internal async Task HandleClosingCoreAsync(Action cancelClose, Action invokeClose)
    {
        if (host.IsPreview || closingConfirmed) return;
        if (shutdownPending)
        {
            cancelClose();
            return;
        }
        if (!host.CanClose(out var reason))
        {
            cancelClose();
            if (!string.IsNullOrWhiteSpace(reason))
            {
                toastText.Text = reason;
                toastText.IsVisible = true;
            }
            return;
        }
        cancelClose();
        shutdownPending = true;
        DisposeTrayIcon();
        try
        {
            await host.DisposeAsync();
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("Error disposing host during shutdown: " + ex);
        }
        finally
        {
            closingConfirmed = true;
            shutdownPending = false;
            invokeClose();
        }
    }

    void BindModalFocus(Control shell)
    {
        // Each overlay keeps a separate return point, including confirmations
        // opened inside Settings. Do not leave Play reachable behind a dialog.
        Grid[] layers = [customizeOverlay, settingsOverlay, whatsNewOverlay, confirmOverlay];
        // Keep the entry focus outline on the button itself. An overlay can
        // become visible before Avalonia has positioned its adorner layer.
        foreach (var button in new[] { settingsCloseButton, customizeCloseButton, whatsNewCloseButton, confirmOkButton })
        {
            var border = button.BorderBrush;
            var thickness = button.BorderThickness;
            button.GotFocus += (_, _) =>
            {
                button.BorderBrush = ForgeTheme.TextPrimary;
                if (thickness.Left == 0) button.BorderThickness = new Thickness(2);
            };
            button.LostFocus += (_, _) =>
            {
                button.BorderBrush = border;
                button.BorderThickness = thickness;
            };
        }
        var previous = new Dictionary<Grid, IInputElement?>();
        foreach (var layer in layers)
        {
            KeyboardNavigation.SetTabNavigation(layer, KeyboardNavigationMode.Cycle);
            layer.PropertyChanged += (_, change) =>
            {
                if (change.Property != IsVisibleProperty) return;
                // A held Enter must not repeat into the newly focused dialog
                // button or back into its opener when the dialog closes.
                if (enterDown) suppressEnterUntilRelease = true;
                if (layer.IsVisible) previous[layer] = FocusManager?.GetFocusedElement();
                var top = layers.LastOrDefault(item => item.IsVisible);
                shell.IsEnabled = top == null;
                foreach (var item in layers)
                    item.IsEnabled = item == top || !item.IsVisible;
                if (!layer.IsVisible && previous.Remove(layer, out var restore) &&
                    restore is Control { IsEffectivelyVisible: true, IsEffectivelyEnabled: true } opener &&
                    opener.Focus(NavigationMethod.Tab)) return;
                if (top == null || top.IsKeyboardFocusWithin) return;
                var first = top == confirmOverlay ? confirmOkButton :
                    top == whatsNewOverlay ? whatsNewCloseButton :
                    top == settingsOverlay ? settingsCloseButton : customizeCloseButton;
                first.Focus();
            };
        }
    }

    void OnWindowKeyDown(object? sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter)
        {
            enterDown = true;
            if (suppressEnterUntilRelease)
            {
                e.Handled = true;
                return;
            }
        }
        if (HandleShortcutKey(e.Key))
            e.Handled = true;
    }

    internal bool HandleShortcutKey(Key key)
    {
        if (key == Key.Escape)
        {
            if (confirmOverlay.IsVisible || pendingConfirm != null)
            {
                UiSoundEffects.PlayButtonBlip();
                ResolveConfirm(false);
                return true;
            }
            if (whatsNewOverlay.IsVisible || showingWhatsNew)
            {
                UiSoundEffects.PlayButtonBlip();
                CloseWhatsNewOverlay();
                return true;
            }
            if (settingsOverlay.IsVisible || showingSettings)
            {
                UiSoundEffects.PlayButtonBlip();
                showingSettings = false;
                settingsOverlay.IsVisible = false;
                return true;
            }
            if (customizeOverlay.IsVisible || showingCustomize)
            {
                UiSoundEffects.PlayButtonBlip();
                showingCustomize = false;
                customizeOverlay.IsVisible = false;
                return true;
            }
            return false;
        }

        if (key == Key.Enter && (confirmOverlay.IsVisible || pendingConfirm != null))
        {
            UiSoundEffects.PlayButtonBlip();
            ResolveConfirm(!confirmCancelButton.IsFocused);
            return true;
        }

        return false;
    }

    public void ShowUnhandledErrorToast(Exception exception)
    {
        if (exception != null)
        {
            try { host.ReportUnhandledUiException(exception); } catch { }
        }
        var summary = exception?.Message;
        if (string.IsNullOrWhiteSpace(summary)) summary = "An unexpected interface error occurred.";
        ShowErrorToast("Launcher UI error: " + summary);
    }

    public void ShowErrorToast(string message)
    {
        void Apply()
        {
            unhandledErrorText.Text = message;
            unhandledErrorBanner.IsVisible = true;
        }
        if (Dispatcher.UIThread.CheckAccess()) Apply();
        else Dispatcher.UIThread.Post(Apply);
    }

    void BuildUnhandledErrorBanner()
    {
        var dismiss = ForgeTheme.GhostButton("✕", 11.5, new Thickness(8, 3));
        AutomationProperties.SetName(dismiss, "Dismiss UI error notice");
        dismiss.Click += (_, _) => unhandledErrorBanner.IsVisible = false;

        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        unhandledErrorText.VerticalAlignment = VerticalAlignment.Center;
        grid.Children.Add(unhandledErrorText);
        Grid.SetColumn(dismiss, 1);
        grid.Children.Add(dismiss);
        unhandledErrorBanner.Child = grid;
    }

    void InitializeTrayIconIfSupported()
    {
        if (host.IsPreview || trayIcon != null)
            return;
        try
        {
            var openItem = new NativeMenuItem("Open Clonedivers");
            openItem.Click += (_, _) => Dispatcher.UIThread.Post(RestoreFromTray);

            trayEndSessionItem = new NativeMenuItem("End Session") { IsEnabled = false };
            trayEndSessionItem.Click += (_, _) =>
            {
                var dispatch = CaptureTraySessionAction();
                Dispatcher.UIThread.Post(async () => await dispatch());
            };

            var quitItem = new NativeMenuItem("Quit");
            quitItem.Click += (_, _) => Dispatcher.UIThread.Post(() =>
            {
                if (host.CanClose(out _))
                {
                    RestoreFromTray();
                    Close();
                }
                else
                {
                    RestoreFromTray();
                    if (Application.Current?.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime d && d.MainWindow != null)
                        WindowsTaskbar.BringToFront(this);
                }
            });

            var menu = new NativeMenu();
            menu.Items.Add(openItem);
            menu.Items.Add(trayEndSessionItem);
            menu.Items.Add(new NativeMenuItemSeparator());
            menu.Items.Add(quitItem);

            trayIcon = new TrayIcon
            {
                Icon = ForgeTheme.CreateWindowIcon(),
                ToolTipText = "Clonedivers",
                Menu = menu,
                IsVisible = true
            };
            trayIcon.Clicked += (_, _) => Dispatcher.UIThread.Post(RestoreFromTray);

            if (Application.Current != null)
            {
                var icons = new TrayIcons { trayIcon };
                TrayIcon.SetIcons(Application.Current, icons);
            }
        }
        catch
        {
            DisposeTrayIcon();
        }
    }

    internal static string TrayStatus(ForgeHomeState state) => !state.IsSessionRunning
        ? "Clonedivers"
        : state.SecondaryActionLabel == ForgeTacticalCopy.CancelLaunchButton
            ? "Clonedivers — Launching (click to open)"
            : "Clonedivers — Session Running (click to open)";

    void HideToTray()
    {
        if (trayIcon == null) return;
        try
        {
            ShowInTaskbar = false;
            Hide();
        }
        catch
        {
            // A missing tray must leave an ordinary route back to the launcher.
            RestoreFromTray();
        }
    }

    void RestoreFromTray()
    {
        try
        {
            ShowInTaskbar = true;
            if (!IsVisible) Show();
            WindowsTaskbar.BringToFront(this);
        }
        catch { }
    }

    // Bind a queued native click to the session displayed when it was clicked.
    // A replacement can have exactly the same menu text.
    internal Func<Task> CaptureTraySessionAction()
    {
        var item = trayEndSessionItem;
        var label = item?.Header;
        var displayed = traySession;
        return () => displayed != null && displayed == traySession && item == trayEndSessionItem
            ? DispatchTraySessionActionAsync(label) : Task.CompletedTask;
    }

    internal Task HandleTraySessionActionAsync() => CaptureTraySessionAction()();

    async Task DispatchTraySessionActionAsync(string? label)
    {
        if (shutdownPending || closingConfirmed || label == null || trayEndSessionItem?.Header != label) return;
        var displayed = traySession;
        RestoreFromTray();
        var s = host.GetHomeState();
        if (!s.IsSessionRunning || s.IsBusy || displayed != traySession ||
            displayed != (s.InstallRoot, s.DiagnosticsRevision)) return;
        var cancel = s.SecondaryActionLabel == ForgeTacticalCopy.CancelLaunchButton;
        var expected = cancel ? ForgeTacticalCopy.CancelLaunchButton : "End Session";
        if (label != expected || (!cancel && !s.PrimaryActionEnabled)) return;
        var action = cancel ? label : s.PrimaryActionLabel;
        if (!pendingActions.Add(action)) return;
        try
        {
            if (cancel) await host.TriggerSecondaryActionAsync();
            else await host.TriggerPrimaryActionAsync();
        }
        finally { pendingActions.Remove(action); }
    }

    internal void DisposeTrayIcon()
    {
        var icon = trayIcon;
        trayIcon = null;
        trayEndSessionItem = null;
        traySession = null;
        try
        {
            if (Application.Current != null)
                TrayIcon.SetIcons(Application.Current, null);
        }
        catch { }
        if (icon == null) return;
        try
        {
            icon.IsVisible = false;
            icon.Dispose();
        }
        catch { }
    }

    public static void DisposeApplicationTrayIcons()
    {
        void Cleanup()
        {
            try
            {
                var app = Application.Current;
                if (app == null) return;
                if (app.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime { MainWindow: ForgeShellWindow shell })
                    shell.DisposeTrayIcon();
                var icons = TrayIcon.GetIcons(app);
                if (icons != null)
                {
                    TrayIcon.SetIcons(app, null);
                    foreach (var icon in icons)
                    {
                        try
                        {
                            icon.IsVisible = false;
                            icon.Dispose();
                        }
                        catch { }
                    }
                }
            }
            catch { }
        }

        if (Dispatcher.UIThread.CheckAccess())
        {
            Cleanup();
        }
        else
        {
            try
            {
                if (!Dispatcher.UIThread.InvokeAsync(Cleanup).GetTask().Wait(TimeSpan.FromMilliseconds(500)))
                    Cleanup();
            }
            catch
            {
                Cleanup();
            }
        }
    }

    void HandleAttentionRequest()
    {
        if (!IsVisible) RestoreFromTray();
        WindowsTaskbar.FlashAttention(this);
    }

    Control BuildHeaderBar()
    {
        headerStatusBadge.Child = headerStatusText;

        AutomationProperties.SetAutomationId(muteButton, "HeaderSoundButton");
        ToolTip.SetTip(muteButton, "Toggle Star Wars holoterminal UI sound effects");
        muteButton.Click += (_, _) =>
        {
            host.ToggleSoundEffects();
            if (host.GetHomeState().SoundEffectsEnabled)
                UiSoundEffects.PlayButtonBlip();
            RefreshAll();
        };

        AutomationProperties.SetName(settingsButton, "Settings and diagnostics");
        AutomationProperties.SetAutomationId(settingsButton, "HeaderSettingsButton");
        settingsButton.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            await OpenSettingsAsync();
        };

        var left = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12, VerticalAlignment = VerticalAlignment.Center };
        left.Children.Add(ForgeTheme.HeaderMark(30));
        var titles = new StackPanel { Spacing = 1, VerticalAlignment = VerticalAlignment.Center };
        titles.Children.Add(ForgeTheme.Label("CLONEDIVERS", 19, ForgeTheme.TextPrimary, FontWeight.ExtraBold, wrap: false));
        titles.Children.Add(headerSubtitle);
        left.Children.Add(titles);

        var right = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center };
        right.Children.Add(headerStatusBadge);
        right.Children.Add(muteButton);
        right.Children.Add(settingsButton);

        var grid = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("*,Auto"),
            Margin = new Thickness(28, 15, 28, 10)
        };
        grid.Children.Add(left);
        Grid.SetColumn(right, 1);
        grid.Children.Add(right);
        return grid;
    }

    Control BuildUpdateBanner()
    {
        updateBannerWhatsNew.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            var version = host.GetHomeState().UpdateBanner?.Version;
            await OpenWhatsNewAsync(version);
        };
        updateBannerAction.Background = ForgeTheme.CtaBlue;
        updateBannerAction.BorderThickness = new Thickness(0);
        updateBannerAction.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            await host.TriggerUpdateBannerActionAsync();
        };
        updateBannerDismiss.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            host.DismissUpdateBanner();
        };

        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center };
        buttons.Children.Add(updateBannerWhatsNew);
        buttons.Children.Add(updateBannerAction);
        buttons.Children.Add(updateBannerDismiss);

        var row = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        updateBannerText.VerticalAlignment = VerticalAlignment.Center;
        row.Children.Add(updateBannerText);
        Grid.SetColumn(buttons, 1);
        row.Children.Add(buttons);
        updateBanner.Child = row;
        return updateBanner;
    }

    bool IsCurrentStepDown()
    {
        var home = host.GetHomeState();
        return !shutdownPending && !closingConfirmed && stepDownBanner.IsVisible &&
            !home.IsBusy && !home.IsSessionRunning && shownStepDown != null && shownStepDown == home.StepDownBanner;
    }

    Control BuildStepDownBanner()
    {
        stepDownAcceptButton.Background = ForgeTheme.CtaPrimary;
        stepDownAcceptButton.Foreground = ForgeTheme.TextOnAccent;
        stepDownAcceptButton.BorderThickness = new Thickness(0);
        stepDownAcceptButton.FontWeight = FontWeight.Bold;
        stepDownAcceptButton.Click += async (_, _) =>
        {
            if (!IsCurrentStepDown()) return;
            UiSoundEffects.PlayButtonBlip();
            await host.AcceptStepDownAsync();
        };
        stepDownDismissButton.Click += (_, _) =>
        {
            if (!IsCurrentStepDown()) return;
            UiSoundEffects.PlayButtonBlip();
            host.DismissStepDownBanner();
        };

        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center };
        buttons.Children.Add(stepDownAcceptButton);
        buttons.Children.Add(stepDownDismissButton);

        var row = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        stepDownBannerText.VerticalAlignment = VerticalAlignment.Center;
        row.Children.Add(stepDownBannerText);
        Grid.SetColumn(buttons, 1);
        row.Children.Add(buttons);
        stepDownBanner.Child = row;
        return stepDownBanner;
    }

    Control BuildSelfInstallBanner()
    {
        selfInstallAcceptButton.BorderBrush = ForgeTheme.ClonesAccent;
        selfInstallAcceptButton.Foreground = ForgeTheme.ClonesAccent;
        selfInstallAcceptButton.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            await host.InstallSelfShortcutsAsync();
        };
        selfInstallDismissButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            host.DismissSelfInstallBanner();
        };

        var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center };
        buttons.Children.Add(selfInstallAcceptButton);
        buttons.Children.Add(selfInstallDismissButton);

        var row = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        selfInstallBannerText.VerticalAlignment = VerticalAlignment.Center;
        row.Children.Add(selfInstallBannerText);
        Grid.SetColumn(buttons, 1);
        row.Children.Add(buttons);
        selfInstallBanner.Child = row;
        return selfInstallBanner;
    }

    Control BuildFooterBar()
    {
        steamFooterLink.Click += (_, _) => host.OpenSteamLibrary();
        ToolTip.SetTip(versionFooter, "Squad Match Code · Co-op players with the same code can join each other across any Star Wars skin or texture tier.");
        var grid = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("*,Auto"),
            Margin = new Thickness(28, 6, 28, 12)
        };
        steamFooterLink.HorizontalAlignment = HorizontalAlignment.Left;
        grid.Children.Add(steamFooterLink);
        versionFooter.VerticalAlignment = VerticalAlignment.Center;
        Grid.SetColumn(versionFooter, 1);
        grid.Children.Add(versionFooter);
        return grid;
    }

    Control BuildHomeView()
    {
        var viewport = new Grid();
        var stack = new StackPanel { Spacing = 13, Margin = new Thickness(28, 2, 28, 0) };

        // 1. Three Hero Universe Cards with Star Wars holoterminal faction bars & 150ms hover transitions
        var cardsGrid = new UniformGrid { Columns = 3, Rows = 1 };
        var specs = new[]
        {
            ("regular", "Regular", "SUPER EARTH", "Original visuals + gameplay preset"),
            ("clonedivers", "Clones", "FOR THE REPUBLIC", "Clone Troopers + CIS Droids"),
            ("empire", "Empire", "GALACTIC EMPIRE", "Stormtroopers + Imperial Walkers")
        };

        for (int i = 0; i < specs.Length; i++)
        {
            var (id, title, tag, desc) = specs[i];
            var accent = ForgeTheme.AccentForMode(id);

            var topBar = new Border
            {
                Height = 3,
                CornerRadius = new CornerRadius(11, 11, 0, 0),
                Background = ForgeTheme.MutedBarForMode(id),
                Transitions = ForgeTheme.CreateSmoothTransitions(Border.BackgroundProperty, Border.BorderBrushProperty)
            };
            modeTopBars[id] = topBar;

            var badgeText = ForgeTheme.Label("", 10.5, accent, FontWeight.Bold, wrap: false);
            var badge = new Border
            {
                CornerRadius = new CornerRadius(999),
                Padding = new Thickness(10, 3),
                BorderThickness = new Thickness(1),
                HorizontalAlignment = HorizontalAlignment.Center,
                MinHeight = 22,
                Child = badgeText
            };
            modeBadges[id] = badge;
            modeBadgeTexts[id] = badgeText;

            var body = new StackPanel
            {
                Spacing = 6,
                Margin = new Thickness(14, 13, 14, 13),
                HorizontalAlignment = HorizontalAlignment.Center
            };
            var emblem = ForgeTheme.FactionEmblem(id, 60);
            var slogan = ForgeTheme.Label(tag, 10, accent, FontWeight.Bold, TextAlignment.Center, wrap: false);
            viewport.SizeChanged += (_, e) =>
            {
                var compact = e.NewSize.Height < 450;
                emblem.IsVisible = slogan.IsVisible = !compact;
                body.Margin = compact ? new Thickness(10, 6) : new Thickness(14, 13);
                body.Spacing = compact ? 3 : 6;
            };
            body.Children.Add(emblem);
            body.Children.Add(ForgeTheme.Label(title, 18, ForgeTheme.TextPrimary, FontWeight.Bold, TextAlignment.Center, wrap: false));
            body.Children.Add(slogan);
            body.Children.Add(ForgeTheme.Label(desc, 11.5, ForgeTheme.TextSecondary, FontWeight.Normal, TextAlignment.Center));
            body.Children.Add(badge);

            var cardGrid = new DockPanel();
            DockPanel.SetDock(topBar, Dock.Top);
            cardGrid.Children.Add(topBar);
            cardGrid.Children.Add(body);

            var cardBorder = new Border
            {
                Background = ForgeTheme.BgSurface,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(2),
                CornerRadius = new CornerRadius(12),
                ClipToBounds = true,
                Transitions = ForgeTheme.CreateSmoothTransitions(Border.BackgroundProperty, Border.BorderBrushProperty),
                Child = cardGrid
            };
            modeCards[id] = cardBorder;

            var btn = new Button
            {
                Content = cardBorder,
                Background = Brushes.Transparent,
                BorderThickness = new Thickness(0),
                Padding = new Thickness(0),
                Margin = new Thickness(i == 0 ? 0 : 6, 0, i == 2 ? 0 : 6, 0),
                HorizontalAlignment = HorizontalAlignment.Stretch,
                VerticalAlignment = VerticalAlignment.Stretch,
                HorizontalContentAlignment = HorizontalAlignment.Stretch,
                VerticalContentAlignment = VerticalAlignment.Stretch,
                Cursor = new Cursor(StandardCursorType.Hand)
            };
            btn.PointerEntered += (_, _) =>
            {
                hoveredModeId = id;
                ApplyModeCardVisuals(host.GetHomeState());
            };
            btn.PointerExited += (_, _) =>
            {
                if (hoveredModeId == id) hoveredModeId = null;
                ApplyModeCardVisuals(host.GetHomeState());
            };
            AutomationProperties.SetName(btn, title);
            btn.Click += async (_, _) =>
            {
                var before = host.GetHomeState();
                if (before.ControlsLocked || string.Equals(before.Mode, id, StringComparison.OrdinalIgnoreCase)) return;
                UiSoundEffects.PlayModeSwitch();
                ApplyModeCardVisuals(before with { Mode = id, IsModeAppliedOnDisk = false });
                statusHeadline.Text = OperationProgress.CheckingLoadout(id);
                await host.SelectModeAsync(id);
            };
            modeButtons[id] = btn;
            cardsGrid.Children.Add(btn);
        }
        stack.Children.Add(cardsGrid);

        // 2. Compact Loadout Summary Bar
        customizeSizePill.Child = customizeSizePillText;
        AutomationProperties.SetAutomationId(customizeSummaryText, "LoadoutSummaryText");
        AutomationProperties.SetName(customizeOpenButton, "Customize loadout options");
        AutomationProperties.SetAutomationId(customizeOpenButton, "CustomizeOpenButton");
        customizeOpenButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            showingCustomize = true;
            var s = host.GetHomeState();
            showingAdvanced = string.Equals(s.Mode, "regular", StringComparison.OrdinalIgnoreCase);
            RefreshCustomizeDrawer();
            customizeOverlay.IsVisible = true;
        };

        var custLeft = new StackPanel { Spacing = 2, VerticalAlignment = VerticalAlignment.Center };
        custLeft.Children.Add(customizeSummaryTitle);
        custLeft.Children.Add(customizeSummaryText);

        var custRight = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 10, VerticalAlignment = VerticalAlignment.Center };
        custRight.Children.Add(customizeSizePill);
        custRight.Children.Add(customizeOpenButton);

        var custGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        custGrid.Children.Add(custLeft);
        Grid.SetColumn(custRight, 1);
        custGrid.Children.Add(custRight);
        customizeStrip.Child = custGrid;
        stack.Children.Add(customizeStrip);

        // 2b. Live Squad Lobby, Offline Shareable Loadout Codes & 1-Click Match Host Bar (#3 + v2.9 Feature 2)
        AutomationProperties.SetAutomationId(squadLobbyStrip, "SquadOnlineBar");
        AutomationProperties.SetAutomationId(squadLobbyMembersText, "SquadOnlineMembersText");
        AutomationProperties.SetAutomationId(squadCopyCodeButton, "SquadCopyCodeButton");
        AutomationProperties.SetAutomationId(squadPasteMatchButton, "SquadPasteMatchButton");
        AutomationProperties.SetAutomationId(squadPickHostButton, "SquadPickHostButton");
        AutomationProperties.SetAutomationId(squadMatchHostButton, "SquadMatchHostButton");
        AutomationProperties.SetName(squadCopyCodeButton, "Copy shareable squad loadout code");
        AutomationProperties.SetName(squadPasteMatchButton, "Paste squad loadout code and match");
        AutomationProperties.SetName(squadPickHostButton, "Select squad host");
        AutomationProperties.SetName(squadMatchHostButton, "Match Host loadout and Battle Director");
        ToolTip.SetTip(squadCopyCodeButton, "Copy an offline shareable cd29:... loadout code (zero account, IP, or path data)");
        ToolTip.SetTip(squadPasteMatchButton, "Read a cd29:... squad loadout code from your clipboard and align faction, enemies, theater, optional mods & Battle Director");
        squadCopyCodeButton.Click += async (_, _) =>
        {
            if (shutdownPending || closingConfirmed) return;
            var current = host.GetHomeState();
            if (string.IsNullOrWhiteSpace(current.SquadLoadoutCode)) return;
            UiSoundEffects.PlayButtonBlip();
            try
            {
                if (WriteClipboardTextAsyncOverride != null)
                    await WriteClipboardTextAsyncOverride(current.SquadLoadoutCode);
                else if (Clipboard is { } cb)
                    await cb.SetTextAsync(current.SquadLoadoutCode);
                host.NotifySquadCodeCopied(current.SquadLoadoutCode);
            }
            catch (Exception ex)
            {
                ShowErrorToast("Couldn't copy squad loadout code: " + ex.Message);
            }
        };
        squadPasteMatchButton.Click += async (_, _) =>
        {
            var current = host.GetHomeState();
            if (shutdownPending || closingConfirmed || current.ControlsLocked) return;
            UiSoundEffects.PlayModeSwitch();
            string? raw = null;
            try
            {
                if (ReadClipboardTextAsyncOverride != null)
                    raw = await ReadClipboardTextAsyncOverride();
                else if (Clipboard is { } cb)
                    raw = await Avalonia.Input.Platform.ClipboardExtensions.TryGetTextAsync(cb);
            }
            catch (Exception ex)
            {
                ShowErrorToast("Couldn't read clipboard: " + ex.Message);
                return;
            }
            await host.ApplySquadLoadoutCodeAsync(raw);
        };
        squadPickHostButton.IsVisible = false;
        squadPickHostButton.Click += async (_, _) =>
        {
            var current = host.GetHomeState();
            if (shutdownPending || closingConfirmed || current.ControlsLocked) return;
            var nextKey = ForgeSquadLobbyHelper.CycleNextHostKey(current);
            if (nextKey == null) return;
            await host.SelectSquadHostAsync(nextKey);
        };
        squadLobbyMembersText.PointerPressed += async (_, _) =>
        {
            var current = host.GetHomeState();
            if (shutdownPending || closingConfirmed || current.ControlsLocked) return;
            var peersNow = current.SquadLobby?.Count(m => !m.IsSelf) ?? 0;
            if (peersNow <= 1) return;
            var nextKey = ForgeSquadLobbyHelper.CycleNextHostKey(current);
            if (nextKey != null) await host.SelectSquadHostAsync(nextKey);
        };
        squadMatchHostButton.BorderBrush = ForgeTheme.ClonesAccent;
        squadMatchHostButton.Foreground = ForgeTheme.ClonesAccent;
        squadMatchHostButton.FontWeight = FontWeight.Bold;
        squadMatchHostButton.Click += async (_, _) =>
        {
            var current = host.GetHomeState();
            if (shutdownPending || closingConfirmed || current.ControlsLocked) return;
            var target = ForgeSquadLobbyHelper.SelectMatchTarget(current);
            if (target == null) return;
            UiSoundEffects.PlayModeSwitch();
            await host.MatchSquadHostAsync(target);
        };

        squadLobbyCountPill.Padding = new Thickness(7, 1);
        var squadHeaderRow = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 7,
            VerticalAlignment = VerticalAlignment.Center,
            Children =
            {
                squadDot,
                squadHeaderLabel,
                squadLobbyCountPill
            }
        };
        squadLobbyMembersText.TextTrimming = TextTrimming.CharacterEllipsis;
        var squadLeft = new StackPanel
        {
            Spacing = 2,
            VerticalAlignment = VerticalAlignment.Center,
            Children = { squadHeaderRow, squadLobbyMembersText }
        };
        squadSyncedPill.VerticalAlignment = VerticalAlignment.Center;
        var squadRight = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 6,
            VerticalAlignment = VerticalAlignment.Center,
            Children = { squadCopyCodeButton, squadPasteMatchButton, squadPickHostButton, squadSyncedPill, squadMatchHostButton }
        };
        var squadGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 12 };
        squadGrid.Children.Add(squadLeft);
        Grid.SetColumn(squadRight, 1);
        squadGrid.Children.Add(squadRight);
        squadLobbyStrip.Child = squadGrid;
        stack.Children.Add(squadLobbyStrip);

        // 3. Fixed-Height Mission Status & Deterministic Progress Deck
        AutomationProperties.SetAutomationId(statusHeadline, "StatusHeadline");
        AutomationProperties.SetAutomationId(statusDetail, "StatusDetail");
        AutomationProperties.SetAutomationId(toastText, "ToastNotice");
        var statusTop = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*,Auto"), ColumnSpacing = 10 };
        statusTop.Children.Add(statusDot);
        Grid.SetColumn(statusHeadline, 1);
        statusTop.Children.Add(statusHeadline);
        statusMetrics.VerticalAlignment = VerticalAlignment.Center;
        Grid.SetColumn(statusMetrics, 2);
        statusTop.Children.Add(statusMetrics);

        var deckStack = new StackPanel { Spacing = 6 };
        deckStack.Children.Add(statusDeckTopLine);
        deckStack.Children.Add(statusTop);
        deckStack.Children.Add(statusDetail);
        deckStack.Children.Add(homeProgress);
        toastText.IsVisible = false;
        deckStack.Children.Add(toastText);
        statusDeck.Child = deckStack;
        stack.Children.Add(statusDeck);

        // 4. Hero Primary CTA (+ optional contextual secondary button)
        AutomationProperties.SetName(heroButton, "Primary action");
        AutomationProperties.SetAutomationId(heroButton, "HeroPrimaryButton");
        AutomationProperties.SetAutomationId(secondaryButton, "HeroSecondaryButton");
        // A second click on a stale Launch label must not invoke a new Cancel
        // action. Once visibly updated, distinct actions remain usable.
        heroButton.Click += async (_, _) =>
        {
            var label = heroButton.Content?.ToString() ?? "";
            var state = host.GetHomeState();
            if (shutdownPending || closingConfirmed || !heroButton.IsEffectivelyEnabled || !state.PrimaryActionEnabled ||
                state.PrimaryActionLabel != label || !pendingActions.Add(label)) return;
            try
            {
                if (label.Contains("LAUNCH", StringComparison.OrdinalIgnoreCase))
                    UiSoundEffects.PlayLaunchConfirm();
                else
                    UiSoundEffects.PlayButtonBlip();
                await host.TriggerPrimaryActionAsync();
            }
            finally { pendingActions.Remove(label); }
        };
        secondaryButton.IsVisible = false;
        secondaryButton.Margin = new Thickness(10, 0, 0, 0);
        secondaryButton.Click += async (_, _) =>
        {
            var label = secondaryButton.Content?.ToString();
            var state = host.GetHomeState();
            if (shutdownPending || closingConfirmed || !secondaryButton.IsEffectivelyEnabled ||
                !secondaryButton.IsVisible || state.IsBusy || label == null ||
                state.SecondaryActionLabel != label || !pendingActions.Add(label)) return;
            try
            {
                UiSoundEffects.PlayButtonBlip();
                await host.TriggerSecondaryActionAsync();
            }
            finally { pendingActions.Remove(label); }
        };

        // Keep the actions in view when a banner reduces the available height.
        // The status and loadout remain keyboard-accessible in their own scroll area.
        var actions = new Grid
        {
            ColumnDefinitions = new ColumnDefinitions("*,Auto"),
            Margin = new Thickness(28, 13, 28, 6)
        };
        actions.Children.Add(heroButton);
        Grid.SetColumn(secondaryButton, 1);
        actions.Children.Add(secondaryButton);

        var home = new Grid
        {
            RowDefinitions = new RowDefinitions("*,Auto"),
            VerticalAlignment = VerticalAlignment.Top
        };
        home.Children.Add(new ScrollViewer
        {
            Content = stack,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto
        });
        Grid.SetRow(actions, 1);
        home.Children.Add(actions);
        viewport.Children.Add(home);
        // Measure the host, whose height changes with the banners. Measuring
        // the shrunken stack instead would keep the compact state after resize.
        viewport.SizeChanged += (_, e) =>
        {
            bool tight = e.NewSize.Height < 550;
            stack.Spacing = tight ? 8 : 10;
            customizeStrip.Padding = new Thickness(16, tight ? 6 : 9);
            squadLobbyStrip.Padding = new Thickness(16, tight ? 5 : 8);
            statusDeck.MinHeight = tight ? 0 : 88;
            statusDeck.Padding = new Thickness(18, tight ? 6 : 11);
            statusDeckTopLine.Margin = new Thickness(0, 0, 0, tight ? 0 : 7);
            deckStack.Spacing = tight ? 2 : 5;
            actions.Margin = new Thickness(28, tight ? 8 : 11, 28, 6);
        };
        return viewport;
    }

    readonly Button customizeCloseButton = ForgeTheme.GhostButton("✕", 13, new Thickness(10, 5));
    readonly Button settingsCloseButton = ForgeTheme.GhostButton("✕", 13, new Thickness(10, 5));

    void BuildCustomizeOverlay()
    {
        var backdrop = new Border { Background = Brushes.Transparent };
        backdrop.PointerPressed += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            showingCustomize = false;
            customizeOverlay.IsVisible = false;
        };
        customizeOverlay.Children.Add(backdrop);

        var closeBtn = customizeCloseButton;
        AutomationProperties.SetName(closeBtn, "Close customize drawer");
        closeBtn.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            showingCustomize = false;
            customizeOverlay.IsVisible = false;
        };

        var header = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), Margin = new Thickness(0, 0, 0, 4) };
        var titleStack = new StackPanel { Spacing = 2 };
        titleStack.Children.Add(drawerTitle);
        titleStack.Children.Add(drawerSubtitle);
        header.Children.Add(titleStack);
        Grid.SetColumn(closeBtn, 1);
        closeBtn.VerticalAlignment = VerticalAlignment.Top;
        header.Children.Add(closeBtn);

        // ── Top Section (Always Visible): Performance Preset Card ──
        var hwDot = new Border
        {
            Width = 7,
            Height = 7,
            CornerRadius = new CornerRadius(4),
            Background = ForgeTheme.ClonesAccent,
            VerticalAlignment = VerticalAlignment.Center
        };
        var hwRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { hwDot, drawerHardwareText } };

        AutomationProperties.SetAutomationId(autoTierToggle, "AutoTierToggle");
        AutomationProperties.SetName(autoTierToggle, "Auto performance tier");
        var autoSwitchRow = BuildSwitchRow(
            "Auto (Recommended)",
            "Matches textures to your detected GPU & RAM.",
            autoTierToggle);
        autoTierToggle.IsCheckedChanged += async (_, _) =>
        {
            if (updatingControls) return;
            UiSoundEffects.PlayButtonBlip();
            if (autoTierToggle.IsChecked == true)
            {
                await host.SetPerformanceTierAsync(PerformanceTierAdvisor.Auto);
            }
            else
            {
                var s = host.GetHomeState();
                var currentConcrete = PerformanceTierAdvisor.NormalizeConcreteTier(s.PerformanceTier, s.Hardware);
                await host.SetPerformanceTierAsync(currentConcrete);
            }
        };

        var tierListStack = new StackPanel { Spacing = 3 };
        foreach (var tier in PerformanceTierAdvisor.Tiers)
        {
            var dot = new Border
            {
                Width = 10,
                Height = 10,
                CornerRadius = new CornerRadius(5),
                BorderThickness = new Thickness(1.5),
                BorderBrush = ForgeTheme.BorderStrong,
                VerticalAlignment = VerticalAlignment.Center
            };
            tierDots[tier.Id] = dot;

            var recPill = ForgeTheme.Pill("AUTO", ForgeTheme.InfoBg, ForgeTheme.InfoText, ForgeTheme.InfoBorder, 9.5);
            recPill.Padding = new Thickness(7, 1);
            recPill.IsVisible = false;
            tierRecPills[tier.Id] = recPill;

            var titleRow = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                VerticalAlignment = VerticalAlignment.Center,
                Children =
                {
                    ForgeTheme.Label(tier.DisplayName, 12.5, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false),
                    recPill
                }
            };
            var profileDesc = ForgeTheme.Label(
                CustomizeTierDescriptions.GetValueOrDefault(tier.Id, tier.Description),
                11,
                ForgeTheme.TextSecondary,
                wrap: false);

            var leftTextStack = new StackPanel
            {
                Spacing = 1,
                VerticalAlignment = VerticalAlignment.Center,
                Children = { titleRow, profileDesc }
            };

            var leftCluster = new StackPanel
            {
                Orientation = Orientation.Horizontal,
                Spacing = 8,
                VerticalAlignment = VerticalAlignment.Center,
                Children = { dot, leftTextStack }
            };

            var rightHint = ForgeTheme.Label(TierMemoryHints.GetValueOrDefault(tier.Id, ""), 11, ForgeTheme.TextSecondary, alignment: TextAlignment.Right, wrap: false);
            rightHint.VerticalAlignment = VerticalAlignment.Center;

            var rowGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 8 };
            rowGrid.Children.Add(leftCluster);
            Grid.SetColumn(rightHint, 1);
            rowGrid.Children.Add(rightHint);

            var tierIdCopy = tier.Id;
            async Task SelectTierAsync()
            {
                if (updatingControls || host.GetHomeState().ControlsLocked) return;
                UiSoundEffects.PlayButtonBlip();
                await host.SetPerformanceTierAsync(tierIdCopy);
            }
            var rowBorder = new ActionCardBorder(SelectTierAsync)
            {
                Background = ForgeTheme.BgCanvas,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(7),
                Padding = new Thickness(9, 3),
                Transitions = ForgeTheme.CreateSmoothTransitions(Border.BackgroundProperty, Border.BorderBrushProperty),
                Cursor = new Cursor(StandardCursorType.Hand),
                Child = rowGrid
            };
            AutomationProperties.SetAutomationId(rowBorder, $"TierRow-{tier.Id}");
            AutomationProperties.SetName(rowBorder, $"{tier.DisplayName} — {CustomizeTierDescriptions.GetValueOrDefault(tier.Id, tier.Description)}");
            tierRows[tier.Id] = rowBorder;
            tierListStack.Children.Add(rowBorder);
        }

        var perfStack = new StackPanel
        {
            Spacing = 4,
            Children = { hwRow, ForgeTheme.HoloAccentLine(margin: new Thickness(0)), autoSwitchRow, tierListStack }
        };
        var perfCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(9),
            Padding = new Thickness(10, 6),
            Child = perfStack
        };
        drawerPerfSection.Children.Add(ForgeTheme.Label("PERFORMANCE PRESET", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        drawerPerfSection.Children.Add(perfCard);

        // ── Battle Director & LEGO Star Wars Arcade Section (Visible by default above Advanced ▸) ──
        var directorHeaderGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        directorHeaderGrid.Children.Add(ForgeTheme.Label("BATTLE DIRECTOR", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        var hotReloadPill = ForgeTheme.Pill("LIVE 2S HOT-RELOAD", ForgeTheme.InfoBg, ForgeTheme.InfoText, ForgeTheme.InfoBorder, 9);
        hotReloadPill.Padding = new Thickness(7, 1);
        Grid.SetColumn(hotReloadPill, 1);
        directorHeaderGrid.Children.Add(hotReloadPill);

        var directorWrap = new UniformGrid { Columns = 2, Rows = 2 };
        var directorOptions = ForgeDirectorConfig.Options;
        for (int i = 0; i < directorOptions.Count; i++)
        {
            var opt = directorOptions[i];
            var pill = BuildSegmentedPill(opt.Title, (i % 2) == 0);
            pill.FontSize = 11;
            pill.Padding = new Thickness(5, 4);
            if (i < 2) pill.Margin = new Thickness(0, 0, (i % 2) == 0 ? 5 : 0, 4);
            AutomationProperties.SetAutomationId(pill, $"DirectorPill-{opt.Id}");
            ToolTip.SetTip(pill, opt.Description);
            var optId = opt.Id;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                await host.SetBattleDirectorModeAsync(optId);
            };
            directorPills[opt.Id] = pill;
            directorWrap.Children.Add(pill);
        }

        AutomationProperties.SetAutomationId(directorDescLabel, "BattleDirectorDescription");
        var directorCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(9),
            Padding = new Thickness(10, 7),
            Child = new StackPanel
            {
                Spacing = 4,
                Children = { directorWrap, directorDescLabel, directorLiveNoteLabel }
            }
        };
        drawerDirectorSection.Children.Add(directorHeaderGrid);
        drawerDirectorSection.Children.Add(directorCard);

        // ── Unified Cockpit, Comms & Sidearm Control Deck (v2.9 Feature 3 — live ≤2s hot-reload, zero squad hash churn) ──
        var cockpitHeaderGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        cockpitHeaderGrid.Children.Add(ForgeTheme.Label("COCKPIT, COMMS & SIDEARM", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        var cockpitLivePill = ForgeTheme.Pill("LOCAL · ZERO HASH CHURN", ForgeTheme.InfoBg, ForgeTheme.InfoText, ForgeTheme.InfoBorder, 9);
        cockpitLivePill.Padding = new Thickness(7, 1);
        Grid.SetColumn(cockpitLivePill, 1);
        cockpitHeaderGrid.Children.Add(cockpitLivePill);

        AutomationProperties.SetAutomationId(tacticalRadioToggle, "TacticalRadioToggle");
        AutomationProperties.SetName(tacticalRadioToggle, "Tactical Star Wars Radio and Holocomm");
        var radioSwitchRow = BuildSwitchRow(
            "Tactical Radio & Holocomm",
            "Clone Command & Imperial Fleet chimes + captions (live ≤2s).",
            tacticalRadioToggle);
        tacticalRadioToggle.IsCheckedChanged += async (_, _) =>
        {
            if (updatingControls || host.GetHomeState().IsBusy) return;
            UiSoundEffects.PlayButtonBlip();
            await host.SetTacticalRadioCommsAsync(tacticalRadioToggle.IsChecked == true);
        };

        AutomationProperties.SetAutomationId(testRadioChimeButton, "TestRadioChimeButton");
        AutomationProperties.SetName(testRadioChimeButton, "Preview tactical radio chime");
        testRadioChimeButton.Click += (_, _) =>
        {
            if (shutdownPending || closingConfirmed) return;
            host.PreviewTacticalRadioChime();
        };
        var radioVolHeader = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        radioVolHeader.Children.Add(ForgeTheme.Label("Transceiver Volume", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false));
        Grid.SetColumn(testRadioChimeButton, 1);
        radioVolHeader.Children.Add(testRadioChimeButton);

        var radioVolGrid = new UniformGrid { Columns = 3 };
        var radioPresets = ForgeDirectorConfig.RadioVolumePresets;
        for (int i = 0; i < radioPresets.Count; i++)
        {
            var (pct, label) = radioPresets[i];
            var pill = BuildSegmentedPill(label, i < radioPresets.Count - 1);
            pill.FontSize = 10.5;
            pill.Padding = new Thickness(4, 4);
            AutomationProperties.SetAutomationId(pill, $"RadioVolPill-{pct}");
            var pctCopy = pct;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                await host.SetTacticalRadioVolumeAsync(pctCopy);
            };
            radioVolumePills[pct] = pill;
            radioVolGrid.Children.Add(pill);
        }

        var walkerHeader = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        walkerHeader.Children.Add(ForgeTheme.Label("Walker Cockpit", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false));
        var walkerSub = ForgeTheme.Label("AT-RT · AT-ST", 10, ForgeTheme.TextMuted, FontWeight.SemiBold, wrap: false);
        walkerSub.VerticalAlignment = VerticalAlignment.Center;
        Grid.SetColumn(walkerSub, 1);
        walkerHeader.Children.Add(walkerSub);

        var walkerViewGrid = new UniformGrid { Columns = 2 };
        var walkerViewSpecs = new[] { (false, "3P Default"), (true, "1P Canopy") };
        for (int i = 0; i < walkerViewSpecs.Length; i++)
        {
            var (is1P, label) = walkerViewSpecs[i];
            var pill = BuildSegmentedPill(label, i == 0);
            pill.FontSize = 11;
            pill.Padding = new Thickness(5, 4);
            AutomationProperties.SetAutomationId(pill, is1P ? "WalkerViewPill-1P" : "WalkerViewPill-3P");
            var is1PCopy = is1P;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                var cur = host.GetHomeState();
                await host.SetWalkerCockpitAsync(is1PCopy, cur.WalkerHudOpacityPct, cur.WalkerToggleVk);
            };
            walkerViewPills[is1P] = pill;
            walkerViewGrid.Children.Add(pill);
        }

        var walkerOpacityGrid = new UniformGrid { Columns = 4 };
        var opacityPresets = ForgeDirectorConfig.WalkerOpacityPresets;
        for (int i = 0; i < opacityPresets.Count; i++)
        {
            var (pct, label) = opacityPresets[i];
            var pill = BuildSegmentedPill(label, i < opacityPresets.Count - 1);
            pill.FontSize = 10.5;
            pill.Padding = new Thickness(3, 4);
            AutomationProperties.SetAutomationId(pill, $"WalkerOpacityPill-{pct}");
            var pctCopy = pct;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                var cur = host.GetHomeState();
                await host.SetWalkerCockpitAsync(cur.WalkerStartFirstPerson, pctCopy, cur.WalkerToggleVk);
            };
            walkerOpacityPills[pct] = pill;
            walkerOpacityGrid.Children.Add(pill);
        }
        var walkerOpacityRow = new Grid { ColumnDefinitions = new ColumnDefinitions("84,*"), ColumnSpacing = 6 };
        var visorLbl = ForgeTheme.Label("Visor HUD", 11, ForgeTheme.TextSecondary, wrap: false);
        visorLbl.VerticalAlignment = VerticalAlignment.Center;
        walkerOpacityRow.Children.Add(visorLbl);
        Grid.SetColumn(walkerOpacityGrid, 1);
        walkerOpacityRow.Children.Add(walkerOpacityGrid);

        var walkerKeyGrid = new UniformGrid { Columns = 4 };
        var keyPresets = ForgeDirectorConfig.WalkerToggleKeyPresets;
        for (int i = 0; i < keyPresets.Count; i++)
        {
            var (vk, label) = keyPresets[i];
            var pill = BuildSegmentedPill(label, i < keyPresets.Count - 1);
            pill.FontSize = 10.5;
            pill.Padding = new Thickness(3, 4);
            AutomationProperties.SetAutomationId(pill, $"WalkerKeyPill-{vk:X2}");
            var vkCopy = vk;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                var cur = host.GetHomeState();
                await host.SetWalkerCockpitAsync(cur.WalkerStartFirstPerson, cur.WalkerHudOpacityPct, vkCopy);
            };
            walkerKeyPills[vk] = pill;
            walkerKeyGrid.Children.Add(pill);
        }
        var walkerKeyRow = new Grid { ColumnDefinitions = new ColumnDefinitions("84,*"), ColumnSpacing = 6 };
        var keyLbl = ForgeTheme.Label("Camera Key", 11, ForgeTheme.TextSecondary, wrap: false);
        keyLbl.VerticalAlignment = VerticalAlignment.Center;
        walkerKeyRow.Children.Add(keyLbl);
        Grid.SetColumn(walkerKeyGrid, 1);
        walkerKeyRow.Children.Add(walkerKeyGrid);

        var meleeHeader = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        meleeHeader.Children.Add(ForgeTheme.Label("Dedicated Melee Sidearm", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold, wrap: false));
        var meleeSub = ForgeTheme.Label("DEFAULT SLOT", 9.5, ForgeTheme.TextMuted, FontWeight.Bold, wrap: false);
        meleeSub.VerticalAlignment = VerticalAlignment.Center;
        Grid.SetColumn(meleeSub, 1);
        meleeHeader.Children.Add(meleeSub);

        var meleeGrid = new UniformGrid { Columns = 3, Rows = 2 };
        var meleeSpecs = ForgeDirectorConfig.MeleeWeapons;
        for (int i = 0; i < meleeSpecs.Count; i++)
        {
            var (id, label) = meleeSpecs[i];
            bool rightGap = (i % 3) < 2;
            var pill = BuildSegmentedPill(label, rightGap);
            pill.FontSize = 10;
            pill.Padding = new Thickness(3, 5);
            if (i < 3) pill.Margin = new Thickness(0, 0, rightGap ? 5 : 0, 4);
            AutomationProperties.SetAutomationId(pill, $"MeleePill-{id}");
            var idCopy = id;
            pill.Click += async (_, _) =>
            {
                if (updatingControls || host.GetHomeState().IsBusy) return;
                UiSoundEffects.PlayButtonBlip();
                await host.SetDedicatedMeleeWeaponAsync(idCopy);
            };
            meleeWeaponPills[id] = pill;
            meleeGrid.Children.Add(pill);
        }

        var cockpitCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(9),
            Padding = new Thickness(10, 7),
            Child = new StackPanel
            {
                Spacing = 5,
                Children =
                {
                    radioSwitchRow,
                    radioVolHeader,
                    radioVolGrid,
                    ForgeTheme.HoloAccentLine(margin: new Thickness(0, 1, 0, 1)),
                    walkerHeader,
                    walkerViewGrid,
                    walkerOpacityRow,
                    walkerKeyRow,
                    ForgeTheme.HoloAccentLine(margin: new Thickness(0, 1, 0, 1)),
                    meleeHeader,
                    meleeGrid
                }
            }
        };
        drawerCockpitSection.Children.Add(cockpitHeaderGrid);
        drawerCockpitSection.Children.Add(cockpitCard);

        AutomationProperties.SetAutomationId(legoArcadeToggle, "LegoArcadeToggle");
        AutomationProperties.SetName(legoArcadeToggle, "LEGO Star Wars Arcade");
        drawerLegoCard.Child = BuildSwitchRow(
            "LEGO Star Wars Arcade",
            "LEGO stud drops, brick blaster audio & arcade flair.",
            legoArcadeToggle);
        legoArcadeToggle.IsCheckedChanged += async (_, _) =>
        {
            if (updatingControls || host.GetHomeState().ControlsLocked) return;
            UiSoundEffects.PlayButtonBlip();
            await host.SetLegoArcadeAsync(legoArcadeToggle.IsChecked == true);
        };

        // ── Collapsible Advanced ▸ Expander (Collapsed by default!) ──
        var advHeaderGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 8 };
        advHeaderGrid.Children.Add(advancedHeaderLabel);
        advancedHeaderHint.VerticalAlignment = VerticalAlignment.Center;
        Grid.SetColumn(advancedHeaderHint, 1);
        advHeaderGrid.Children.Add(advancedHeaderHint);
        advancedHeaderBorder.Child = advHeaderGrid;
        AutomationProperties.SetAutomationId(advancedHeaderBorder, "CustomizeAdvancedToggle");
        AutomationProperties.SetName(advancedHeaderBorder, "Toggle advanced customization");

        // Advanced 1: Enemy Skin & Squid Skin segmented pills
        var enemyWrap = new UniformGrid { Columns = 3 };
        var enemySpecs = new[]
        {
            ("mixed-droids", "Mixed Bots + CIS"),
            ("all-droids", "All CIS Droids"),
            ("native-automatons", "Native Automatons")
        };
        for (int i = 0; i < enemySpecs.Length; i++)
        {
            var (id, label) = enemySpecs[i];
            var pill = BuildSegmentedPill(label, i < enemySpecs.Length - 1);
            AutomationProperties.SetAutomationId(pill, $"EnemyPill-{id}");
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                var s = host.GetHomeState();
                await host.UpdateCustomizationAsync(id, s.DeltaSquad, s.Covenant, s.Texture, s.SquidSkin);
            };
            enemyPills[id] = pill;
            enemyWrap.Children.Add(pill);
        }

        var squidWrap = new UniformGrid { Columns = 3 };
        var squidSpecs = new[]
        {
            ("mixed-covenant", "Mixed Covenant"),
            ("all-covenant", "All Covenant"),
            ("native-squids", "Native Squids")
        };
        for (int i = 0; i < squidSpecs.Length; i++)
        {
            var (id, label) = squidSpecs[i];
            var pill = BuildSegmentedPill(label, i < squidSpecs.Length - 1);
            AutomationProperties.SetAutomationId(pill, $"SquidPill-{id}");
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                var s = host.GetHomeState();
                await host.UpdateCustomizationAsync(s.EnemySkin, s.DeltaSquad, id != "native-squids", s.Texture, id);
            };
            squidPills[id] = pill;
            squidWrap.Children.Add(pill);
        }

        // Advanced 2: Faction-specific Extras (Clones Delta Squad)
        deltaRow.Background = ForgeTheme.BgElevated;
        deltaRow.BorderBrush = ForgeTheme.BorderSubtle;
        deltaRow.BorderThickness = new Thickness(1);
        deltaRow.CornerRadius = new CornerRadius(9);
        deltaRow.Padding = new Thickness(11, 7);
        deltaRow.Child = BuildSwitchRow("Delta Squad", "Republic Commandos replace standard Clone armor.", deltaToggle);
        deltaToggle.IsCheckedChanged += async (_, _) =>
        {
            if (updatingControls) return;
            UiSoundEffects.PlayButtonBlip();
            var s = host.GetHomeState();
            await host.UpdateCustomizationAsync(s.EnemySkin, deltaToggle.IsChecked == true, s.Covenant, s.Texture, s.SquidSkin);
        };

        drawerVisualExtrasSection.Children.Add(ForgeTheme.Label("ENEMY SKIN", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        drawerVisualExtrasSection.Children.Add(enemyWrap);
        drawerVisualExtrasSection.Children.Add(ForgeTheme.Label("SQUID SKIN", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        drawerVisualExtrasSection.Children.Add(squidWrap);
        drawerVisualExtrasSection.Children.Add(extrasHeaderLabel);
        drawerVisualExtrasSection.Children.Add(deltaRow);

        // Advanced 3: Host Gameplay Controls (#20 + v2.2 Level 12 ULTRAKILL Theater Scale)
        var theaterWrap = new UniformGrid { Columns = 2 };
        var theaterSpecs = new[]
        {
            ("standard", "Standard (D1–11)"),
            ("clone-wars", "L12 ULTRAKILL · Clone Wars")
        };
        for (int i = 0; i < theaterSpecs.Length; i++)
        {
            var (id, label) = theaterSpecs[i];
            var pill = BuildSegmentedPill(label, i < theaterSpecs.Length - 1);
            pill.FontSize = 11;
            AutomationProperties.SetAutomationId(pill, $"TheaterPill-{id}");
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                var s = host.GetHomeState();
                await host.UpdateHostMutatorsAsync(s.HostChaosIntensity, s.HostHeavySeaf, s.HostFasterCorpseCleanup, id);
            };
            theaterPills[id] = pill;
            theaterWrap.Children.Add(pill);
        }

        var chaosWrap = new UniformGrid { Columns = 3 };
        var chaosSpecs = new[] { ("off", "Off"), ("standard", "Standard"), ("total-war", "Total War") };
        for (int i = 0; i < chaosSpecs.Length; i++)
        {
            var (id, label) = chaosSpecs[i];
            var pill = BuildSegmentedPill(label, i < chaosSpecs.Length - 1);
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                var s = host.GetHomeState();
                await host.UpdateHostMutatorsAsync(id, s.HostHeavySeaf, s.HostFasterCorpseCleanup, s.HostTheaterPreset);
            };
            chaosPills[id] = pill;
            chaosWrap.Children.Add(pill);
        }

        var seafWrap = new UniformGrid { Columns = 3 };
        var seafSpecs = new[] { ("standard", "Standard"), ("heavy", "Heavy"), ("constant", "Constant") };
        for (int i = 0; i < seafSpecs.Length; i++)
        {
            var (id, label) = seafSpecs[i];
            var pill = BuildSegmentedPill(label, i < seafSpecs.Length - 1);
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                var s = host.GetHomeState();
                await host.UpdateHostMutatorsAsync(s.HostChaosIntensity, id, s.HostFasterCorpseCleanup, s.HostTheaterPreset);
            };
            seafPills[id] = pill;
            seafWrap.Children.Add(pill);
        }

        corpseCleanupToggle.IsCheckedChanged += async (_, _) =>
        {
            if (updatingControls) return;
            UiSoundEffects.PlayButtonBlip();
            var s = host.GetHomeState();
            await host.UpdateHostMutatorsAsync(s.HostChaosIntensity, s.HostHeavySeaf, corpseCleanupToggle.IsChecked == true, s.HostTheaterPreset);
        };

        var warWrap = new UniformGrid { Columns = 2, Rows = 2 };
        var warSpecs = new[]
        {
            ("hellforge", "HellForge War"),
            ("open", "All Planets Open"),
            ("live", "Live Mirror"),
            ("custom", "Custom")
        };
        for (int i = 0; i < warSpecs.Length; i++)
        {
            var (id, label) = warSpecs[i];
            var pill = BuildSegmentedPill(label, (i % 2) == 0);
            pill.FontSize = 11;
            if (i < 2) pill.Margin = new Thickness(0, 0, (i % 2) == 0 ? 5 : 0, 5);
            AutomationProperties.SetAutomationId(pill, $"WarPill-{id}");
            pill.Click += async (_, _) =>
            {
                if (updatingControls) return;
                UiSoundEffects.PlayButtonBlip();
                await host.SetGalacticWarAsync(id);
            };
            warPills[id] = pill;
            warWrap.Children.Add(pill);
        }

        var hostCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(11, 9),
            Child = new StackPanel
            {
                Spacing = 8,
                Children =
                {
                    ForgeTheme.Label("Applies when you host missions · Squad match code stays identical.", 11, ForgeTheme.TextSecondary),
                    ForgeTheme.Label("Galactic War Campaign", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold),
                    warWrap,
                    ForgeTheme.Label("Theater Scale (Experimental)", 11.5, ForgeTheme.ClonesAccent, FontWeight.SemiBold),
                    theaterWrap,
                    theaterDescLabel,
                    ForgeTheme.Label("Chaos Invasions", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold),
                    chaosWrap,
                    ForgeTheme.Label("Heavy SEAF Reinforcements", 11.5, ForgeTheme.TextPrimary, FontWeight.SemiBold),
                    seafWrap,
                    BuildSwitchRow("Faster Corpse Cleanup", "By default, keeps fallen units for 15 seconds or 20 seconds in theater mode.", corpseCleanupToggle)
                }
            }
        };

        advancedBodyPanel.Children.Add(drawerVisualExtrasSection);
        advancedBodyPanel.Children.Add(ForgeTheme.Label("HOST GAMEPLAY CONTROLS", 10.5, ForgeTheme.TextMuted, FontWeight.Bold));
        advancedBodyPanel.Children.Add(hostCard);

        // Smart Footer (#1)
        var previewStack = new StackPanel { Spacing = 2 };
        previewStack.Children.Add(drawerPreviewBadge);
        previewStack.Children.Add(drawerPreviewDetail);
        drawerPreviewBox.Child = previewStack;

        AutomationProperties.SetAutomationId(drawerApplyButton, "CustomizeApplyButton");
        drawerApplyButton.Click += async (_, _) =>
        {
            if (!showingCustomize || shutdownPending || closingConfirmed || !drawerApplyButton.IsEffectivelyEnabled) return;
            var s = host.GetHomeState();
            if (s.IsBusy) return;
            if (s.IsSessionRunning)
            {
                UiSoundEffects.PlayButtonBlip();
                showingCustomize = false;
                customizeOverlay.IsVisible = false;
                return;
            }
            // Host changes are posted to the dispatcher. Never turn a visible Done
            // into Apply, or start work for a loadout or download not yet shown.
            if (shownDrawer == null || !SameDrawerAction(shownDrawer, s))
            {
                RefreshCustomizeDrawer();
                return;
            }
            UiSoundEffects.PlayButtonBlip();
            bool needsApply = s.HasInstallation && !s.IsModeAppliedOnDisk;
            showingCustomize = false;
            customizeOverlay.IsVisible = false;
            if (needsApply)
                await host.ApplyCustomizationNowAsync();
        };

        var drawerScrollBody = new StackPanel { Spacing = 6, Margin = new Thickness(0, 4, 12, 6) };
        drawerScrollBody.Children.Add(drawerPerfSection);
        drawerScrollBody.Children.Add(drawerDirectorSection);
        drawerScrollBody.Children.Add(drawerCockpitSection);
        drawerScrollBody.Children.Add(drawerLegoCard);
        drawerScrollBody.Children.Add(advancedHeaderBorder);
        drawerScrollBody.Children.Add(advancedBodyPanel);

        var drawerFooter = new StackPanel { Spacing = 6, Margin = new Thickness(0, 5, 0, 0) };
        drawerFooter.Children.Add(drawerPreviewBox);
        drawerFooter.Children.Add(drawerApplyButton);

        var drawerDock = new DockPanel { LastChildFill = true };
        DockPanel.SetDock(header, Dock.Top);
        drawerDock.Children.Add(header);
        DockPanel.SetDock(drawerFooter, Dock.Bottom);
        drawerDock.Children.Add(drawerFooter);
        drawerScrollViewer = new ScrollViewer
        {
            Content = drawerScrollBody,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto
        };
        drawerScrollViewer.SizeChanged += (_, e) =>
        {
            var compact = e.NewSize.Height < 430;
            drawerScrollBody.Margin = new Thickness(0, compact ? 3 : 4, 12, 6);
            drawerScrollBody.Spacing = compact ? 4 : 6;
            perfCard.Padding = new Thickness(10, compact ? 4 : 6);
            perfStack.Spacing = compact ? 3 : 4;
            tierListStack.Spacing = compact ? 2 : 3;
            foreach (var row in tierRows.Values)
                row.Padding = new Thickness(9, compact ? 2 : 3);
        };
        drawerDock.Children.Add(drawerScrollViewer);

        var drawerPanel = new Border
        {
            Width = 440,
            HorizontalAlignment = HorizontalAlignment.Right,
            VerticalAlignment = VerticalAlignment.Stretch,
            Background = ForgeTheme.BgSurface,
            BorderBrush = ForgeTheme.BorderStrong,
            BorderThickness = new Thickness(1, 0, 0, 0),
            Padding = new Thickness(18, 9),
            Child = drawerDock
        };
        customizeOverlay.Children.Add(drawerPanel);
    }

    static ToggleButton BuildSegmentedPill(string label, bool rightGap)
    {
        var pill = new ToggleButton
        {
            Content = label,
            FontSize = 11.5,
            FontWeight = FontWeight.SemiBold,
            Foreground = ForgeTheme.TextPrimary,
            Background = ForgeTheme.BgCanvas,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(8),
            Padding = new Thickness(6, 7),
            Margin = new Thickness(0, 0, rightGap ? 5 : 0, 0),
            HorizontalAlignment = HorizontalAlignment.Stretch,
            HorizontalContentAlignment = HorizontalAlignment.Center,
            Cursor = new Cursor(StandardCursorType.Hand)
        };
        AutomationProperties.SetName(pill, label);
        return pill;
    }

    static Grid BuildSwitchRow(string title, string subtitle, ToggleSwitch toggle)
    {
        var text = new StackPanel { Spacing = 2, VerticalAlignment = VerticalAlignment.Center };
        text.Children.Add(ForgeTheme.Label(title, 12.5, ForgeTheme.TextPrimary, FontWeight.SemiBold));
        text.Children.Add(ForgeTheme.Label(subtitle, 11, ForgeTheme.TextSecondary));
        toggle.VerticalAlignment = VerticalAlignment.Center;
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 10 };
        grid.Children.Add(text);
        Grid.SetColumn(toggle, 1);
        grid.Children.Add(toggle);
        return grid;
    }

    Task ToggleAdvancedSectionAsync()
    {
        UiSoundEffects.PlayButtonBlip();
        showingAdvanced = !showingAdvanced;
        RefreshCustomizeDrawer();
        var expanded = showingAdvanced;
        var keepFocus = advancedHeaderBorder.IsFocused;
        var generation = advancedHeaderBorder.Generation;
        Dispatcher.UIThread.Post(() =>
        {
            if (generation != advancedHeaderBorder.Generation || expanded != showingAdvanced ||
                !advancedHeaderBorder.IsEffectivelyVisible || !advancedHeaderBorder.IsEffectivelyEnabled) return;
            if (keepFocus)
            {
                if (advancedHeaderBorder.IsFocused) advancedHeaderBorder.BringIntoView();
            }
            else if (expanded) drawerScrollViewer?.ScrollToEnd();
            else drawerScrollViewer?.ScrollToHome();
        }, DispatcherPriority.Loaded);
        return Task.CompletedTask;
    }

    Control BuildSetupView()
    {
        AutomationProperties.SetAutomationId(setupBackButton, "SetupBackButton");
        AutomationProperties.SetAutomationId(setupHeadline, "SetupHeadline");
        AutomationProperties.SetAutomationId(setupDetail, "SetupDetail");
        AutomationProperties.SetAutomationId(setupPrimaryButton, "SetupPrimaryButton");
        setupBackButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            host.ExitSetup();
        };

        string[] stepNames = ["1. Space & Steam", "2. Install & Copy", "3. Account Sync", "4. Mod Pack"];
        for (int i = 0; i < 4; i++)
        {
            var lbl = ForgeTheme.Label(stepNames[i], 11.5, ForgeTheme.TextSecondary, FontWeight.SemiBold, TextAlignment.Center, wrap: false);
            var pill = new Border
            {
                Background = ForgeTheme.BgElevated,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(8),
                Padding = new Thickness(8, 7),
                Margin = new Thickness(i == 0 ? 0 : 4, 0, i == 3 ? 0 : 4, 0),
                Child = lbl
            };
            setupStepPills[i] = pill;
            setupStepLabels[i] = lbl;
            stepper.Children.Add(pill);
        }
        setupStepPills[0].PointerReleased += (_, e) =>
        {
            if (e.InitialPressMouseButton != MouseButton.Left) return;
            var st = host.GetSetupState();
            if (st.Step == 2 && !st.IsBusy && !st.GameCopyReady)
            {
                UiSoundEffects.PlayButtonBlip();
                host.ReturnToSetupDriveSelection();
            }
        };

        var expectGrid = new UniformGrid { Columns = 4 };
        var expectItems = new[] { ("~70 GB", "Free disk space"), ("15–35 min", "First-time setup"), ("Steam App", "QR code sign-in"), ("2–3 Prompts", "Windows UAC") };
        for (int i = 0; i < expectItems.Length; i++)
        {
            var (k, v) = expectItems[i];
            var tile = new Border
            {
                Background = ForgeTheme.BgElevated,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(9),
                Padding = new Thickness(10, 9),
                Margin = new Thickness(0, 0, i == expectItems.Length - 1 ? 0 : 8, 0),
                Child = new StackPanel
                {
                    Spacing = 2,
                    Children =
                    {
                        ForgeTheme.Label(k, 13.5, ForgeTheme.ClonesAccent, FontWeight.Bold, TextAlignment.Center, wrap: false),
                        ForgeTheme.Label(v, 11, ForgeTheme.TextSecondary, FontWeight.Normal, TextAlignment.Center)
                    }
                }
            };
            expectGrid.Children.Add(tile);
        }

        setupSteamPill.Child = setupSteamPillText;
        setupSpacePill.Child = setupSpacePillText;
        var checksRow = new WrapPanel { Orientation = Orientation.Horizontal };
        setupSteamPill.Margin = new Thickness(0, 0, 8, 4);
        setupSpacePill.Margin = new Thickness(0, 0, 8, 4);
        checksRow.Children.Add(setupSteamPill);
        checksRow.Children.Add(setupSpacePill);

        setupBrowseCustomButton.Click += async (_, _) => await host.BrowseSetupFolderAsync(existing: false);
        setupUseExistingButton.Click += async (_, _) => await host.BrowseSetupFolderAsync(existing: true);
        var folderActions = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto,Auto"), ColumnSpacing = 8 };
        setupFolderDisplay.VerticalAlignment = VerticalAlignment.Center;
        folderActions.Children.Add(setupFolderDisplay);
        Grid.SetColumn(setupBrowseCustomButton, 1);
        folderActions.Children.Add(setupBrowseCustomButton);
        Grid.SetColumn(setupUseExistingButton, 2);
        folderActions.Children.Add(setupUseExistingButton);

        setupStage1Panel.Children.Add(expectGrid);
        setupStage1Panel.Children.Add(checksRow);
        setupStage1Panel.Children.Add(ForgeTheme.Label("CHOOSE INSTALL DRIVE (OUTSIDE STEAM & ONEDRIVE)", 11, ForgeTheme.TextMuted, FontWeight.Bold));
        setupStage1Panel.Children.Add(setupDrivesList);
        setupStage1Panel.Children.Add(folderActions);

        var substepsCard = new Border
        {
            Background = ForgeTheme.BgSurface,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(14, 10)
        };
        var substepStack = new StackPanel { Spacing = 5 };
        string[] substepNames = ["Download & install HellForge 0.5.0 (518 MB)", "Copy or download Helldivers 2 build 25480438", "Enable isolated sandbox & verify runner"];
        for (int i = 0; i < 3; i++)
        {
            var dot = new Border { Width = 9, Height = 9, CornerRadius = new CornerRadius(5), Background = ForgeTheme.BorderStrong, VerticalAlignment = VerticalAlignment.Center };
            var txt = ForgeTheme.Label(substepNames[i], 12.5, ForgeTheme.TextSecondary, FontWeight.Medium);
            setupSubstepDots[i] = dot;
            setupSubstepTexts[i] = txt;
            var r = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 9, Children = { dot, txt } };
            substepStack.Children.Add(r);
        }
        substepsCard.Child = substepStack;

        setupQrImage.Width = 156;
        setupQrImage.Height = 156;
        setupQrCard.Padding = new Thickness(14, 10);
        var qrFrame = new Border
        {
            Background = Brushes.White,
            CornerRadius = new CornerRadius(8),
            Padding = new Thickness(7),
            HorizontalAlignment = HorizontalAlignment.Center,
            Child = setupQrImage
        };
        var qrText = new StackPanel
        {
            Spacing = 5,
            VerticalAlignment = VerticalAlignment.Center,
            Children =
            {
                ForgeTheme.Label("Approve Steam Sign-In", 15, ForgeTheme.TextPrimary, FontWeight.Bold),
                ForgeTheme.Label("1. Open the Steam mobile app on your phone.", 12, ForgeTheme.TextSecondary),
                ForgeTheme.Label("2. Tap the Steam Guard shield → Scan QR code.", 12, ForgeTheme.TextSecondary),
                ForgeTheme.Label("3. Approve sign-in so HellForge can download build 25480438.", 12, ForgeTheme.TextSecondary)
            }
        };
        var qrGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*"), ColumnSpacing = 16 };
        qrGrid.Children.Add(qrFrame);
        Grid.SetColumn(qrText, 1);
        qrGrid.Children.Add(qrText);
        setupQrCard.Child = qrGrid;

        AutomationProperties.SetAutomationId(setupChangeDriveButton, "SetupChangeDriveButton");
        setupChangeDriveButton.Margin = new Thickness(0, 0, 16, 0);
        setupChangeDriveButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            host.ReturnToSetupDriveSelection();
        };
        setupOfficialFallbackButton.HorizontalAlignment = HorizontalAlignment.Left;
        setupOfficialFallbackButton.Click += async (_, _) => await host.OpenOfficialSetupFallbackAsync();
        var stage2Links = new WrapPanel
        {
            Orientation = Orientation.Horizontal,
            Children = { setupChangeDriveButton, setupOfficialFallbackButton }
        };

        setupStage2Panel.Spacing = 9;
        setupStage2Panel.Children.Add(substepsCard);
        setupStage2Panel.Children.Add(setupQrCard);
        setupStage2Panel.Children.Add(stage2Links);

        for (int i = 0; i < 5; i++)
        {
            var badgeText = ForgeTheme.Label((i + 1).ToString(), 11.5, ForgeTheme.TextPrimary, FontWeight.Bold, TextAlignment.Center, wrap: false);
            var badge = new Border
            {
                Width = 26,
                Height = 26,
                CornerRadius = new CornerRadius(13),
                Background = ForgeTheme.BgPill,
                BorderBrush = ForgeTheme.BorderStrong,
                BorderThickness = new Thickness(1),
                VerticalAlignment = VerticalAlignment.Center,
                Child = badgeText
            };
            var title = ForgeTheme.Label("", 13, ForgeTheme.TextPrimary, FontWeight.SemiBold);
            var sub = ForgeTheme.Label("", 11.5, ForgeTheme.TextSecondary);
            var textStack = new StackPanel { Spacing = 1, Children = { title, sub } };
            var row = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*"), ColumnSpacing = 12 };
            row.Children.Add(badge);
            Grid.SetColumn(textStack, 1);
            row.Children.Add(textStack);
            var card = new Border
            {
                Background = ForgeTheme.BgSurface,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(9),
                Padding = new Thickness(12, 9),
                Child = row
            };
            syncStepCards[i] = card;
            syncStepBadges[i] = badge;
            syncStepBadgeTexts[i] = badgeText;
            syncStepTitles[i] = title;
            syncStepSubtitles[i] = sub;
            setupStage3Panel.Children.Add(card);
        }

        var textures = new UniformGrid { Columns = 5 };
        var step4Specs = new[]
        {
            ("full", "Full (Ultra)", TierMemoryHints[PerformanceTierAdvisor.Ultra]),
            ("lighter", "High (Streamed)", TierMemoryHints[PerformanceTierAdvisor.High]),
            ("reduced1024", "1024px (Medium)", TierMemoryHints[PerformanceTierAdvisor.Balanced]),
            ("reduced512", "512px (Low / Deck)", TierMemoryHints[PerformanceTierAdvisor.Low512]),
            ("potato256", "256px (Ultra-Potato)", TierMemoryHints[PerformanceTierAdvisor.UltraPotato])
        };
        for (int idx = 0; idx < step4Specs.Length; idx++)
        {
            var (id, title, sub) = step4Specs[idx];
            var content = new StackPanel
            {
                Spacing = 2,
                Children =
                {
                    ForgeTheme.Label(title, 12, ForgeTheme.TextPrimary, FontWeight.Bold, TextAlignment.Center, wrap: false),
                    ForgeTheme.Label(sub, 10.5, ForgeTheme.TextSecondary, FontWeight.Normal, TextAlignment.Center)
                }
            };

            var btn = new Button
            {
                Content = content,
                Background = ForgeTheme.BgElevated,
                BorderBrush = ForgeTheme.BorderSubtle,
                BorderThickness = new Thickness(2),
                CornerRadius = new CornerRadius(9),
                Padding = new Thickness(8, 8),
                Margin = new Thickness(idx == 0 ? 0 : 4, 0, idx == step4Specs.Length - 1 ? 0 : 4, 0),
                HorizontalAlignment = HorizontalAlignment.Stretch,
                HorizontalContentAlignment = HorizontalAlignment.Center,
                Cursor = new Cursor(StandardCursorType.Hand)
            };
            AutomationProperties.SetAutomationId(btn, $"SetupTexture-{id}");
            AutomationProperties.SetName(btn, title);
            btn.Click += async (_, _) =>
            {
                UiSoundEffects.PlayButtonBlip();
                await host.SetSetupTextureAsync(id);
            };
            setupStep4TextureButtons[id] = btn;
            textures.Children.Add(btn);
        }
        setupStep4ConsentBox.Child = setupStep4ConsentText;
        setupStage4Panel.Children.Add(setupStep4ModeText);
        setupStage4Panel.Children.Add(textures);
        setupStage4Panel.Children.Add(setupStep4ConsentBox);

        var progTop = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 10 };
        AutomationProperties.SetAutomationId(setupProgressStage, "SetupProgressStage");
        setupProgressStage.TextWrapping = TextWrapping.Wrap;
        progTop.Children.Add(setupProgressStage);
        Grid.SetColumn(setupProgressMetrics, 1);
        progTop.Children.Add(setupProgressMetrics);
        setupProgressCard.Child = new StackPanel { Spacing = 7, Children = { progTop, setupProgressBar } };

        setupPrimaryButton.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            await host.TriggerSetupPrimaryActionAsync();
        };
        AutomationProperties.SetAutomationId(setupSkipSyncButton, "SetupPlayNowSyncLaterButton");
        setupSkipSyncButton.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            await host.SkipSetupAccountSyncAsync();
        };
        setupSkipSyncButton.IsVisible = false;
        setupSkipSyncButton.Margin = new Thickness(10, 0, 0, 0);

        setupCancelWorkButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            host.CancelSetupWork();
        };
        setupCancelWorkButton.IsVisible = false;
        setupCancelWorkButton.Margin = new Thickness(10, 0, 0, 0);

        var ctaGrid = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto,Auto") };
        ctaGrid.Children.Add(setupPrimaryButton);
        Grid.SetColumn(setupSkipSyncButton, 1);
        ctaGrid.Children.Add(setupSkipSyncButton);
        Grid.SetColumn(setupCancelWorkButton, 2);
        ctaGrid.Children.Add(setupCancelWorkButton);

        var topRow = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*"), ColumnSpacing = 12, Margin = new Thickness(28, 2, 28, 10) };
        topRow.Children.Add(setupBackButton);
        Grid.SetColumn(stepper, 1);
        topRow.Children.Add(stepper);

        var setupBottom = new StackPanel
        {
            Spacing = 9,
            Margin = new Thickness(28, 8, 28, 6),
            Children = { setupProgressCard, ctaGrid }
        };

        var middleStages = new StackPanel
        {
            Spacing = 10,
            Margin = new Thickness(28, 0, 28, 4),
            Children =
            {
                new StackPanel { Spacing = 2, Children = { setupHeadline, setupDetail } },
                setupStage1Panel,
                setupStage2Panel,
                setupStage3Panel,
                setupStage4Panel
            }
        };

        var setupDock = new DockPanel { LastChildFill = true };
        DockPanel.SetDock(topRow, Dock.Top);
        setupDock.Children.Add(topRow);
        DockPanel.SetDock(setupBottom, Dock.Bottom);
        setupDock.Children.Add(setupBottom);
        setupViewport.Content = middleStages;
        setupViewport.HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled;
        setupViewport.VerticalScrollBarVisibility = ScrollBarVisibility.Auto;
        setupViewport.SizeChanged += (_, e) =>
        {
            // Allow for the pinned progress and action rows on short displays.
            var height = e.NewSize.Height;
            setupStage3Panel.Spacing = height < 380 ? 4 : 8;
            foreach (var card in syncStepCards)
                card.Padding = new Thickness(12, height < 320 ? 2 : height < 380 ? 6 : 9);
            RevealSetupQr();
        };
        setupDock.Children.Add(setupViewport);
        return setupDock;
    }

    void BuildSettingsOverlay()
    {
        var backdrop = new Border { Background = Brushes.Transparent };
        backdrop.PointerPressed += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            showingSettings = false;
            settingsOverlay.IsVisible = false;
        };
        settingsOverlay.Children.Add(backdrop);

        var closeBtn = settingsCloseButton;
        AutomationProperties.SetName(closeBtn, "Close settings and diagnostics");
        closeBtn.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            showingSettings = false;
            settingsOverlay.IsVisible = false;
        };

        var header = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), Margin = new Thickness(0, 0, 0, 4) };
        header.Children.Add(ForgeTheme.Label("Settings & Diagnostics", 18, ForgeTheme.TextPrimary, FontWeight.Bold));
        Grid.SetColumn(closeBtn, 1);
        header.Children.Add(closeBtn);

        AutomationProperties.SetAutomationId(settingsVerifyRepairButton, "SettingsVerifyRepairButton");
        settingsVerifyRepairButton.BorderBrush = ForgeTheme.ClonesAccent;
        settingsVerifyRepairButton.Foreground = ForgeTheme.ClonesAccent;

        settingsOpenFolderButton.Click += (_, _) => { if (CanUseSettings(settingsOpenFolderButton)) host.OpenInstallFolder(); };
        settingsLocateButton.Click += async (_, _) => await RunSettingsActionAsync(settingsLocateButton, host.LocateInstallAsync);
        settingsManagerButton.Click += async (_, _) => { if (CanUseSettings(settingsManagerButton)) await host.OpenManagerAsync(); };
        settingsGuidedSetupButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsGuidedSetupButton)) return;
            showingSettings = settingsOverlay.IsVisible = false;
            await host.EnterSetupAsync();
        };
        settingsCleanCacheButton.Click += async (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            settingsCleanCacheButton.Content = "Cleaning…";
            try
            {
                await RunSettingsActionAsync(settingsCleanCacheButton, host.CleanCacheAsync);
            }
            finally
            {
                settingsCleanCacheButton.Content = "Clean Cache";
            }
        };
        settingsVerifyRepairButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsVerifyRepairButton)) return;
            UiSoundEffects.PlayButtonBlip();
            showingSettings = false;
            settingsOverlay.IsVisible = false;
            await host.VerifyAndRepairAsync();
        };
        settingsSyncAccountButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsSyncAccountButton)) return;
            showingSettings = settingsOverlay.IsVisible = false;
            await host.SyncAccountFromSettingsAsync();
        };
        settingsCheckUpdatesButton.Click += async (_, _) => await RunSettingsActionAsync(settingsCheckUpdatesButton, host.CheckUpdatesAsync);

        settingsSfxCheck.IsCheckedChanged += (_, _) =>
        {
            if (updatingControls) return;
            var desired = settingsSfxCheck.IsChecked == true;
            if (host.GetHomeState().SoundEffectsEnabled != desired)
            {
                host.ToggleSoundEffects();
                if (desired) UiSoundEffects.PlayButtonBlip();
                RefreshAll();
            }
        };
        settingsDiscordCheck.IsCheckedChanged += (_, _) =>
        {
            if (updatingControls) return;
            UiSoundEffects.PlayButtonBlip();
            host.SetDiscordRpcEnabled(settingsDiscordCheck.IsChecked == true);
        };
        settingsTrayCheck.IsCheckedChanged += (_, _) =>
        {
            if (updatingControls) return;
            UiSoundEffects.PlayButtonBlip();
            var on = settingsTrayCheck.IsChecked == true;
            minimizeToTrayActive = on;
            host.SetMinimizeToTray(on);
        };

        AutomationProperties.SetAutomationId(settingsCopyAarButton, "SettingsCopyAfterActionButton");
        settingsCopyAarButton.BorderBrush = ForgeTheme.ClonesAccent;
        settingsCopyAarButton.Foreground = ForgeTheme.ClonesAccent;
        settingsCopyAarButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsCopyAarButton) || string.IsNullOrWhiteSpace(latestAfterActionReport)) return;
            var request = diagnosticsRequest;
            UiSoundEffects.PlayButtonBlip();
            try
            {
                if (Clipboard is { } cb)
                {
                    await cb.SetTextAsync(latestAfterActionReport);
                    if (!CurrentSettings(request)) return;
                    settingsCopyAarButton.Content = "Copied After-Action!";
                    await Task.Delay(1600);
                    if (CurrentSettings(request)) settingsCopyAarButton.Content = "Copy After-Action";
                }
            }
            catch (Exception ex) { if (CurrentSettings(request)) settingsUpdateNote.Text = "Couldn't copy to clipboard: " + ex.Message; }
        };
        settingsCopyReportButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsCopyReportButton) || string.IsNullOrWhiteSpace(latestDiscordReport)) return;
            var request = diagnosticsRequest;
            UiSoundEffects.PlayButtonBlip();
            try
            {
                if (Clipboard is { } cb)
                {
                    await cb.SetTextAsync(latestDiscordReport);
                    if (!CurrentSettings(request)) return;
                    settingsCopyReportButton.Content = "Copied for Discord!";
                    await Task.Delay(1600);
                    if (CurrentSettings(request)) settingsCopyReportButton.Content = "Copy Report";
                }
            }
            catch (Exception ex) { if (CurrentSettings(request)) settingsUpdateNote.Text = "Couldn't copy to clipboard: " + ex.Message; }
        };
        settingsSaveReportButton.Click += async (_, _) =>
        {
            if (!CanUseSettings(settingsSaveReportButton)) return;
            var request = diagnosticsRequest;
            UiSoundEffects.PlayButtonBlip();
            try
            {
                var saved = await host.SaveSupportReportAsync();
                if (CurrentSettings(request) && !string.IsNullOrWhiteSpace(saved))
                    settingsUpdateNote.Text = "Support report saved to " + saved;
            }
            catch (Exception ex) { if (CurrentSettings(request)) settingsUpdateNote.Text = "Couldn't save report: " + ex.Message; }
        };

        var installCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(14, 10),
            Child = new StackPanel
            {
                Spacing = 6,
                Children =
                {
                    ForgeTheme.Label("HELLFORGE INSTALLATION & STORAGE", 10.5, ForgeTheme.TextMuted, FontWeight.Bold),
                    settingsInstallPath,
                    settingsDiskUsageText,
                    new WrapPanel
                    {
                        Orientation = Orientation.Horizontal,
                        Children =
                        {
                            WithMargin(settingsOpenFolderButton, new Thickness(0, 0, 6, 4)),
                            WithMargin(settingsLocateButton, new Thickness(0, 0, 6, 4)),
                            WithMargin(settingsManagerButton, new Thickness(0, 0, 6, 4)),
                            WithMargin(settingsGuidedSetupButton, new Thickness(0, 0, 6, 4)),
                            WithMargin(settingsCleanCacheButton, new Thickness(0, 0, 6, 4)),
                            WithMargin(settingsVerifyRepairButton, new Thickness(0, 0, 0, 4))
                        }
                    }
                }
            }
        };

        var prefsWrap = new WrapPanel
        {
            Orientation = Orientation.Horizontal,
            Children =
            {
                WithMargin(settingsSfxCheck, new Thickness(0, 0, 18, 2)),
                WithMargin(settingsDiscordCheck, new Thickness(0, 0, 18, 2)),
                WithMargin(settingsTrayCheck, new Thickness(0, 0, 0, 2))
            }
        };

        var reportPrefs = new StackPanel { Spacing = 4, IsVisible = host is ISessionReportSettings };
        if (host is ISessionReportSettings reports)
        {
            var share = new CheckBox
            {
                Content = "Share session and crash reports", IsChecked = reports.ShareSessionReports,
                FontSize = 12, Foreground = ForgeTheme.TextPrimary
            };
            share.IsCheckedChanged += (_, _) => reports.ShareSessionReports = share.IsChecked == true;
            reportPrefs.Children.Add(share);
            reportPrefs.Children.Add(ForgeTheme.Label(
                "When enabled, Clonedivers sends your player label, version, OS, squad code, mode, tier, GPU, RAM, duration, outcome (completed, recovered, blocked, or failed) and scrubbed error excerpts after game sessions and setup, sync, pack-apply, repair, update, or launch steps to clonedivers-telemetry.goodecraft.com for Discord updates, launcher health, and public GitHub game-crash summaries.",
                12, ForgeTheme.TextSecondary));

            var sharePresence = new CheckBox
            {
                Content = "Share live Squad Lobby presence", IsChecked = reports.ShareSquadPresence,
                FontSize = 12, Foreground = ForgeTheme.TextPrimary, Margin = new Thickness(0, 4, 0, 0)
            };
            AutomationProperties.SetAutomationId(sharePresence, "ShareSquadPresenceCheck");
            sharePresence.IsCheckedChanged += (_, _) => reports.ShareSquadPresence = sharePresence.IsChecked == true;
            reportPrefs.Children.Add(sharePresence);
            reportPrefs.Children.Add(ForgeTheme.Label(
                "Opt-in only: broadcasts an anonymous presence ID, your player label, active mode, squad match code, Battle Director mode, and lobby/playing status every 60s to the shared Squad Lobby so squadmates can see and match your loadout.",
                12, ForgeTheme.TextSecondary));
        }

        var accountUpdateCard = new Border
        {
            Background = ForgeTheme.BgElevated,
            BorderBrush = ForgeTheme.BorderSubtle,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(14, 10),
            Child = new StackPanel
            {
                Spacing = 6,
                Children =
                {
                    ForgeTheme.Label("ACCOUNT, UPDATES & PREFERENCES", 10.5, ForgeTheme.TextMuted, FontWeight.Bold),
                    settingsAccountSummary,
                    settingsUpdateNote,
                    new WrapPanel
                    {
                        Orientation = Orientation.Horizontal,
                        Children =
                        {
                            WithMargin(settingsSyncAccountButton, new Thickness(0, 0, 8, 4)),
                            WithMargin(settingsCheckUpdatesButton, new Thickness(0, 0, 0, 4))
                        }
                    },
                    prefsWrap,
                    reportPrefs
                }
            }
        };

        var reportActions = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 8,
            HorizontalAlignment = HorizontalAlignment.Right,
            Margin = new Thickness(0, 8, 0, 0),
            Children = { settingsCopyAarButton, settingsCopyReportButton, settingsSaveReportButton }
        };

        var modalScrollBody = new StackPanel
        {
            Spacing = 8,
            Margin = new Thickness(0, 8, 12, 4),
            Children =
            {
                installCard,
                accountUpdateCard,
                ForgeTheme.Label("HEALTH CHECKS", 10.5, ForgeTheme.TextMuted, FontWeight.Bold),
                settingsHealthWrap,
                ForgeTheme.Label("DISCORD SUPPORT REPORT", 10.5, ForgeTheme.TextMuted, FontWeight.Bold),
                settingsReportBox
            }
        };

        var modalDock = new DockPanel { LastChildFill = true };
        DockPanel.SetDock(header, Dock.Top);
        modalDock.Children.Add(header);
        DockPanel.SetDock(reportActions, Dock.Bottom);
        modalDock.Children.Add(reportActions);
        modalDock.Children.Add(new ScrollViewer
        {
            Content = modalScrollBody,
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto
        });

        var modalCard = new Border
        {
            Width = 684,
            MaxHeight = 648,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Background = ForgeTheme.BgSurface,
            BorderBrush = ForgeTheme.BorderStrong,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(14),
            Padding = new Thickness(20, 14),
            Child = modalDock
        };
        settingsOverlay.Children.Add(modalCard);
    }

    static DockPanel DialogContent(Control header, Control body, Control actions)
    {
        var panel = new DockPanel();
        DockPanel.SetDock(header, Dock.Top);
        DockPanel.SetDock(actions, Dock.Bottom);
        panel.Children.Add(header);
        panel.Children.Add(actions);
        panel.Children.Add(new ScrollViewer
        {
            Content = body, Margin = new Thickness(0, 12),
            HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled,
            VerticalScrollBarVisibility = ScrollBarVisibility.Auto
        });
        return panel;
    }

    void BuildWhatsNewOverlay()
    {
        var backdrop = new Border { Background = Brushes.Transparent };
        backdrop.PointerPressed += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            CloseWhatsNewOverlay();
        };
        whatsNewOverlay.Children.Add(backdrop);

        var closeIconBtn = ForgeTheme.GhostButton("✕", 12, new Thickness(9, 4));
        AutomationProperties.SetName(closeIconBtn, "Close release highlights");
        closeIconBtn.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            CloseWhatsNewOverlay();
        };

        whatsNewOpenWebButton.Click += (_, _) =>
        {
            if (!string.IsNullOrWhiteSpace(currentWhatsNewUrl) &&
                currentWhatsNewUrl.StartsWith("https://github.com/owendavidgoode/clonedivers/", StringComparison.Ordinal))
            {
                try { Process.Start(new ProcessStartInfo(currentWhatsNewUrl) { UseShellExecute = true }); }
                catch { }
            }
        };

        whatsNewCloseButton.Width = 120;
        whatsNewCloseButton.HorizontalAlignment = HorizontalAlignment.Right;
        whatsNewCloseButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            CloseWhatsNewOverlay();
        };

        var topHeader = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto") };
        topHeader.Children.Add(new StackPanel { Spacing = 2, Children = { whatsNewTitle, whatsNewSubtitle } });
        Grid.SetColumn(closeIconBtn, 1);
        closeIconBtn.VerticalAlignment = VerticalAlignment.Top;
        topHeader.Children.Add(closeIconBtn);

        var bottomBar = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), Margin = new Thickness(0, 6, 0, 0) };
        whatsNewOpenWebButton.VerticalAlignment = VerticalAlignment.Center;
        bottomBar.Children.Add(whatsNewOpenWebButton);
        Grid.SetColumn(whatsNewCloseButton, 1);
        bottomBar.Children.Add(whatsNewCloseButton);

        var card = new Border
        {
            Width = 520,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Background = ForgeTheme.BgSurface,
            BorderBrush = ForgeTheme.ClonesAccent,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(14),
            Padding = new Thickness(22, 18),
            Child = DialogContent(new StackPanel
            {
                Spacing = 12,
                Children = { topHeader, ForgeTheme.HoloAccentLine(ForgeTheme.ClonesBarMuted, new Thickness(0)) }
            }, whatsNewBulletsPanel, bottomBar)
        };
        whatsNewOverlay.Children.Add(card);
    }

    async Task OpenWhatsNewAsync(string? versionOrTag)
    {
        var request = ++highlightsRequest;
        showingWhatsNew = true;
        currentWhatsNewUrl = null;
        whatsNewOpenWebButton.IsEnabled = false;
        whatsNewTitle.Text = string.IsNullOrWhiteSpace(versionOrTag) ? "What's New" : $"What's New in {WhatsNewFetcher.NormalizeTag(versionOrTag)}";
        whatsNewSubtitle.Text = "Loading release highlights…";
        whatsNewBulletsPanel.Children.Clear();
        whatsNewOverlay.IsVisible = true;

        WhatsNewResult result;
        try { result = await host.FetchWhatsNewAsync(versionOrTag); }
        catch (Exception ex) when (ex is HttpRequestException or IOException or OperationCanceledException)
        {
            result = WhatsNewFetcher.BuildFallback(versionOrTag);
        }
        if (!showingWhatsNew || request != highlightsRequest) return;

        currentWhatsNewUrl = result.ReleaseUrl;
        whatsNewOpenWebButton.IsEnabled = !string.IsNullOrWhiteSpace(result.ReleaseUrl);
        whatsNewTitle.Text = $"What's New in {result.Tag}";
        whatsNewSubtitle.Text = result.IsFallback
            ? "Key highlights included in this launcher update:"
            : "Highlights from the official GitHub release:";

        whatsNewBulletsPanel.Children.Clear();
        foreach (var bullet in result.Bullets)
        {
            var marker = ForgeTheme.Label("◆", 10.5, ForgeTheme.ClonesAccent, FontWeight.Bold, wrap: false);
            marker.Margin = new Thickness(0, 2, 0, 0);
            var txt = ForgeTheme.Label(bullet, 12.5, ForgeTheme.TextPrimary);
            var row = new Grid { ColumnDefinitions = new ColumnDefinitions("Auto,*"), ColumnSpacing = 10 };
            row.Children.Add(marker);
            Grid.SetColumn(txt, 1);
            row.Children.Add(txt);
            whatsNewBulletsPanel.Children.Add(row);
        }
    }

    void CloseWhatsNewOverlay()
    {
        showingWhatsNew = false;
        whatsNewOverlay.IsVisible = false;
    }

    void BuildConfirmOverlay()
    {
        confirmCancelButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            ResolveConfirm(false);
        };
        confirmOkButton.Width = 140;
        confirmOkButton.HorizontalAlignment = HorizontalAlignment.Right;
        confirmOkButton.Click += (_, _) =>
        {
            UiSoundEffects.PlayButtonBlip();
            ResolveConfirm(true);
        };

        var buttons = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 10,
            HorizontalAlignment = HorizontalAlignment.Right,
            Children = { confirmCancelButton, confirmOkButton }
        };

        var card = new Border
        {
            Width = 480,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            Background = ForgeTheme.BgSurface,
            BorderBrush = ForgeTheme.BorderStrong,
            BorderThickness = new Thickness(1),
            CornerRadius = new CornerRadius(14),
            Padding = new Thickness(24, 20),
            Child = DialogContent(confirmTitle, confirmBody, buttons)
        };
        confirmOverlay.Children.Add(card);
    }

    static T WithMargin<T>(T control, Thickness margin) where T : Control { control.Margin = margin; return control; }

    Task<bool> ShowConfirmOverlayAsync(ForgeConfirmRequest request)
    {
        var tcs = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        Dispatcher.UIThread.Post(() =>
        {
            pendingConfirm?.TrySetResult(false);
            pendingConfirm = tcs;
            confirmTitle.Text = request.Title;
            confirmBody.Text = request.Body;
            confirmOkButton.Content = request.ConfirmLabel;
            confirmCancelButton.Content = request.CancelLabel;
            confirmOkButton.Background = request.IsDanger ? ForgeTheme.CtaDanger : ForgeTheme.CtaPrimary;
            confirmOkButton.Foreground = request.IsDanger ? ForgeTheme.TextPrimary : ForgeTheme.TextOnAccent;
            confirmOverlay.IsVisible = true;
            confirmOkButton.Focus();
        });
        return tcs.Task;
    }

    void ResolveConfirm(bool accepted)
    {
        confirmOverlay.IsVisible = false;
        var tcs = pendingConfirm;
        pendingConfirm = null;
        tcs?.TrySetResult(accepted);
    }

    async Task<string?> PickFolderAsync(string title)
    {
        var picked = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions { Title = title, AllowMultiple = false });
        return picked.Count > 0 ? picked[0].TryGetLocalPath() : null;
    }

    async Task<string?> SaveFileAsync(string title, string suggestedFileName)
    {
        var ext = Path.GetExtension(suggestedFileName).TrimStart('.');
        var saved = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = title,
            SuggestedFileName = suggestedFileName,
            DefaultExtension = string.IsNullOrEmpty(ext) ? "txt" : ext
        });
        return saved?.TryGetLocalPath();
    }

    Task OpenSettingsAsync()
    {
        showingSettings = true;
        settingsOverlay.IsVisible = true;
        return LoadSettingsDiagnosticsAsync();
    }

    int diagnosticsRequest;
    ForgeDiagnosticsContext? diagnosticsContext;

    bool CurrentSettings(int request)
    {
        if (request != diagnosticsRequest || !showingSettings || !settingsOverlay.IsVisible) return false;
        if (diagnosticsContext == host.GetHomeState().DiagnosticsContext) return true;
        // A click or completed task can beat the host's queued refresh.
        _ = LoadSettingsDiagnosticsAsync();
        return false;
    }

    bool CanUseSettings(Button button) => button.IsEnabled && CurrentSettings(diagnosticsRequest);

    async Task RunSettingsActionAsync(Button button, Func<Task> action)
    {
        if (!CanUseSettings(button)) return;
        int request = diagnosticsRequest;
        button.IsEnabled = false;
        try { await action(); }
        finally
        {
            // A state notification may have already requested the new report.
            if (request == diagnosticsRequest && showingSettings) await LoadSettingsDiagnosticsAsync();
        }
    }

    async Task LoadSettingsDiagnosticsAsync()
    {
        if (!showingSettings || !settingsOverlay.IsVisible) return;
        var request = ++diagnosticsRequest;
        var home = host.GetHomeState();
        diagnosticsContext = home.DiagnosticsContext;
        updatingControls = true;
        try
        {
            // Disk analysis can finish after Settings has been closed and reopened.
            // Do not leave old account details or privileged actions on screen.
            settingsInstallPath.Text = "Loading diagnostics…";
            settingsAccountSummary.Text = settingsDiskUsageText.Text = settingsUpdateNote.Text = "";
            settingsHealthWrap.Children.Clear();
            settingsReportBox.Text = latestDiscordReport = latestAfterActionReport = "";
            settingsCopyAarButton.Content = "Copy After-Action";
            settingsCopyReportButton.Content = "Copy Report";
            settingsLocateButton.IsEnabled = !home.ControlsLocked && !home.IsBusy && !home.IsSessionRunning;
            settingsSfxCheck.IsChecked = home.SoundEffectsEnabled;
            settingsTrayCheck.IsChecked = home.MinimizeToTray;
            settingsDiscordCheck.IsChecked = null;
            settingsDiscordCheck.IsEnabled = false;
            settingsGuidedSetupButton.IsVisible = host.SupportsEmbeddedSetup;
            foreach (var button in new[] { settingsCopyAarButton, settingsCopyReportButton, settingsSaveReportButton, settingsOpenFolderButton,
                settingsManagerButton, settingsGuidedSetupButton, settingsCleanCacheButton, settingsVerifyRepairButton,
                settingsSyncAccountButton, settingsCheckUpdatesButton })
                button.IsEnabled = false;
        }
        finally { updatingControls = false; }
        ForgeDiagnosticsState diag;
        try { diag = await host.GetDiagnosticsAsync(); }
        catch (Exception)
        {
            if (CurrentSettings(request))
                settingsInstallPath.Text = "Diagnostics unavailable. Reopen Settings to retry.";
            return;
        }
        if (!CurrentSettings(request)) return;
        home = host.GetHomeState();
        if (diag.InstallRoot != home.InstallRoot)
        {
            settingsInstallPath.Text = "Installation changed. Reopen Settings to retry.";
            return;
        }
        bool idle = !home.ControlsLocked && !home.IsBusy && !home.IsSessionRunning;
        updatingControls = true;
        try
        {
            settingsDiscordCheck.IsEnabled = true;
            settingsCopyAarButton.IsEnabled = !string.IsNullOrWhiteSpace(diag.AfterActionReportText);
            settingsCopyReportButton.IsEnabled = !string.IsNullOrWhiteSpace(diag.DiscordReportText);
            settingsSaveReportButton.IsEnabled = !string.IsNullOrWhiteSpace(diag.RawReportText);
            settingsInstallPath.Text = diag.InstallRoot ?? "No HellForge folder selected";
            settingsDiskUsageText.Text = diag.DiskUsageSummary;
            settingsDiskUsageText.IsVisible = !string.IsNullOrWhiteSpace(diag.DiskUsageSummary);
            settingsAccountSummary.Text = diag.AccountSummary;
            settingsUpdateNote.Text = diag.UpdateMessage ?? $"Launcher v{diag.AppVersion}";
            settingsUpdateNote.IsVisible = true;
            settingsOpenFolderButton.IsEnabled = !string.IsNullOrWhiteSpace(diag.InstallRoot);
            settingsManagerButton.IsEnabled = idle && diag.CanOpenManager;
            settingsGuidedSetupButton.IsVisible = host.SupportsEmbeddedSetup;
            settingsGuidedSetupButton.IsEnabled = idle && diag.CanOpenSetup;
            settingsCleanCacheButton.IsEnabled = idle && diag.CanCleanCache;
            settingsVerifyRepairButton.IsEnabled = idle && diag.CanVerifyAndRepair;
            settingsSyncAccountButton.IsEnabled = idle && diag.CanSyncAccount;
            settingsCheckUpdatesButton.IsEnabled = diag.CanCheckUpdates && !diag.IsCheckingUpdates;
            settingsCheckUpdatesButton.Content = diag.IsCheckingUpdates ? "Checking…" : "Check Updates";

            settingsSfxCheck.IsChecked = home.SoundEffectsEnabled;
            settingsDiscordCheck.IsChecked = diag.DiscordRpcEnabled;
            settingsTrayCheck.IsChecked = home.MinimizeToTray;
            minimizeToTrayActive = home.MinimizeToTray;

            settingsHealthWrap.Children.Clear();
            foreach (var item in diag.HealthChecks)
            {
                var bg = item.Healthy ? ForgeTheme.SuccessBg : item.Warning ? ForgeTheme.WarningBg : ForgeTheme.DangerBg;
                var fg = item.Healthy ? ForgeTheme.SuccessText : item.Warning ? ForgeTheme.WarningText : ForgeTheme.DangerText;
                var border = item.Healthy ? ForgeTheme.SuccessBorder : item.Warning ? ForgeTheme.WarningBorder : ForgeTheme.DangerBorder;
                var pill = ForgeTheme.Pill($"{item.Name}: {item.Status}", bg, fg, border, 11.5);
                pill.Margin = new Thickness(0, 0, 8, 6);
                settingsHealthWrap.Children.Add(pill);
            }

            latestDiscordReport = diag.DiscordReportText;
            latestAfterActionReport = diag.AfterActionReportText;
            settingsReportBox.Text = latestDiscordReport;
        }
        finally { updatingControls = false; }
    }

    void RefreshAll()
    {
        homeView.IsVisible = !showingSetup;
        setupView.IsVisible = showingSetup;
        customizeOverlay.IsVisible = showingCustomize;
        settingsOverlay.IsVisible = showingSettings;
        whatsNewOverlay.IsVisible = showingWhatsNew;

        var home = host.GetHomeState();
        if (showingSettings && diagnosticsContext != home.DiagnosticsContext)
            _ = LoadSettingsDiagnosticsAsync();
        minimizeToTrayActive = home.MinimizeToTray;
        headerSubtitle.Text = home.PlatformTag;
        AutomationProperties.SetName(muteButton, home.SoundEffectsEnabled ? "Mute sound effects" : "Unmute sound effects");
        muteButton.Content = home.SoundEffectsEnabled ? "🔊" : "🔇";
        muteButton.Foreground = home.SoundEffectsEnabled ? ForgeTheme.ClonesAccent : ForgeTheme.TextMuted;
        versionFooter.Text = string.IsNullOrWhiteSpace(home.SquadMatchHash)
            ? $"v{home.AppVersion}"
            : $"{home.SquadMatchHash} · v{home.AppVersion}";

        ApplyBadgeTone(headerStatusBadge, headerStatusText, home.HeaderBadgeText, home.HeaderBadgeTone);

        if (trayIcon != null)
        {
            try { trayIcon.ToolTipText = TrayStatus(home); }
            catch
            {
                DisposeTrayIcon();
                if (!IsVisible && !shutdownPending && !closingConfirmed) RestoreFromTray();
            }
        }

        if (trayEndSessionItem != null)
        {
            bool canCancelLaunch = home.IsSessionRunning &&
                !home.IsBusy &&
                string.Equals(home.SecondaryActionLabel, ForgeTacticalCopy.CancelLaunchButton, StringComparison.Ordinal);
            trayEndSessionItem.Header = canCancelLaunch ? ForgeTacticalCopy.CancelLaunchButton : "End Session";
            trayEndSessionItem.IsEnabled = canCancelLaunch || (home.IsSessionRunning && !home.IsBusy && home.PrimaryActionEnabled);
            traySession = trayEndSessionItem.IsEnabled ? (home.InstallRoot, home.DiagnosticsRevision) : null;
        }

        var gameWindowActive = home.IsSessionRunning && !home.IsBusy && home.Progress == null;
        if (!host.IsPreview)
        {
            if (gameWindowActive && !wasGameWindowActive && minimizeToTrayActive)
                HideToTray();
            else if (!home.IsSessionRunning && wasSessionRunning && !IsVisible)
                RestoreFromTray();
        }
        wasSessionRunning = home.IsSessionRunning;
        wasGameWindowActive = gameWindowActive;

        // Update banner (never hijacks Play!)
        if (home.UpdateBanner is { } banner && !showingSetup)
        {
            updateBanner.IsVisible = true;
            updateBanner.Background = banner.IsFailed ? ForgeTheme.DangerBg : ForgeTheme.InfoBg;
            updateBanner.BorderBrush = banner.IsFailed ? ForgeTheme.DangerBorder : ForgeTheme.InfoBorder;
            updateBannerText.Text = banner.Message;
            updateBannerAction.Content = banner.ActionLabel;
            updateBannerAction.IsEnabled = !home.IsBusy;
            updateBannerWhatsNew.IsVisible = !banner.IsRestartReady;
            updateBannerDismiss.IsVisible = !banner.IsRestartReady;
        }
        else
        {
            updateBanner.IsVisible = false;
        }

        // Step-Down Banner (#29)
        if (home.StepDownBanner is { } stepDown && !showingSetup && !home.IsBusy && !home.IsSessionRunning)
        {
            shownStepDown = stepDown;
            stepDownBanner.IsVisible = true;
            stepDownBannerText.Text = stepDown.Reason;
            stepDownAcceptButton.Content = stepDown.ActionLabel;
        }
        else
        {
            shownStepDown = null;
            stepDownBanner.IsVisible = false;
        }

        // Smart Self-Install Banner (#31)
        if (home.SelfInstallBanner is { } selfInstall && !showingSetup && !home.IsBusy && !home.IsSessionRunning)
        {
            selfInstallBanner.IsVisible = true;
            selfInstallBannerText.Text = selfInstall.Message;
            selfInstallAcceptButton.Content = selfInstall.ActionLabel;
        }
        else
        {
            selfInstallBanner.IsVisible = false;
        }

        RefreshHome(home);
        if (showingCustomize) RefreshCustomizeDrawer();
        if (showingSetup) RefreshSetup(host.GetSetupState());
        else if (lastQrRows != null) ClearSetupQr();
    }

    void ApplyModeCardVisuals(ForgeHomeState s)
    {
        foreach (var (id, card) in modeCards)
        {
            bool selected = string.Equals(s.Mode, id, StringComparison.OrdinalIgnoreCase);
            bool hovered = !s.ControlsLocked && string.Equals(hoveredModeId, id, StringComparison.OrdinalIgnoreCase);
            var accent = ForgeTheme.AccentForMode(id);

            card.Background = selected
                ? ForgeTheme.BgSelected
                : hovered ? ForgeTheme.BgSurfaceHover : ForgeTheme.BgSurface;
            card.BorderBrush = selected
                ? accent
                : hovered ? ForgeTheme.BorderStrong : ForgeTheme.BorderSubtle;
            modeTopBars[id].Background = selected || hovered ? accent : ForgeTheme.MutedBarForMode(id);
            modeButtons[id].IsEnabled = !s.ControlsLocked;
            AutomationProperties.SetItemStatus(modeButtons[id], selected ? "Selected" : "");

            var badge = modeBadges[id];
            var badgeText = modeBadgeTexts[id];
            badge.IsVisible = true;
            if (selected)
            {
                badge.Background = ForgeTheme.GlowForMode(id);
                badge.BorderBrush = accent;
                badgeText.Foreground = accent;
                badgeText.Text = s.IsModeAppliedOnDisk ? "ACTIVE" : "SELECTED";
            }
            else
            {
                badge.Background = Brushes.Transparent;
                badge.BorderBrush = Brushes.Transparent;
                badgeText.Foreground = hovered ? ForgeTheme.TextSecondary : ForgeTheme.TextMuted;
                badgeText.Text = s.ControlsLocked
                    ? s.IsSessionRunning ? "LOCKED WHILE PLAYING" : "BUSY"
                    : "CLICK TO SELECT";
            }
        }
    }

    static void ShowSizePreview(Border box, TextBlock badge, PackSizePreview preview)
    {
        bool cached = preview.IsRegular || (preview.TotalFiles > 0 && preview.DownloadFiles == 0);
        bool info = preview.TotalFiles == 0 || preview.BadgeText.StartsWith("Resume:", StringComparison.OrdinalIgnoreCase);
        box.Background = cached ? ForgeTheme.SuccessBg : info ? ForgeTheme.InfoBg : ForgeTheme.WarningBg;
        box.BorderBrush = cached ? ForgeTheme.SuccessBorder : info ? ForgeTheme.InfoBorder : ForgeTheme.WarningBorder;
        badge.Foreground = cached ? ForgeTheme.SuccessText : info ? ForgeTheme.InfoText : ForgeTheme.WarningText;
        badge.Text = preview.BadgeText;
    }

    void RefreshHome(ForgeHomeState s)
    {
        ApplyModeCardVisuals(s);

        statusDeckTopLine.Background = ForgeTheme.MutedBarForMode(s.Mode);

        // Concise Loadout summary strip (#1, #10, #25)
        customizeSummaryTitle.Text = s.Mode == "regular"
            ? "STANDARD LOADOUT"
            : s.Mode == "empire" ? "EMPIRE LOADOUT" : "CLONES LOADOUT";
        customizeSummaryText.Text = ForgeTacticalCopy.FormatLoadoutSummary(
            s.Mode,
            s.EnemySkin,
            s.DeltaSquad,
            s.Covenant,
            s.AutoPerformanceTier,
            s.PerformanceTier,
            s.Hardware,
            s.HostChaosIntensity,
            s.HostHeavySeaf,
            s.HostFasterCorpseCleanup,
            s.SquidSkin,
            s.HostTheaterPreset);
        customizeOpenButton.Content = s.Mode == "regular" ? "Host Rules ▸" : "Customize ▸";
        customizeOpenButton.IsVisible = true;
        customizeOpenButton.IsEnabled = !s.IsBusy;

        ShowSizePreview(customizeSizePill, customizeSizePillText, s.SizePreview);

        // Live Squad Lobby, Offline Shareable Loadout Codes & 1-Click Match Host bar (#3 + v2.9 Feature 2)
        squadLobbyStrip.IsVisible = true;
        squadCopyCodeButton.IsVisible = true;
        squadCopyCodeButton.IsEnabled = !string.IsNullOrWhiteSpace(s.SquadLoadoutCode);
        squadPasteMatchButton.IsVisible = true;
        squadPasteMatchButton.IsEnabled = !s.ControlsLocked;

        var peers = s.SquadSharingEnabled && s.SquadLobby is { Count: > 0 }
            ? s.SquadLobby.Where(m => !m.IsSelf).ToArray()
            : [];
        if (peers.Length > 0)
        {
            squadDot.Background = ForgeTheme.Success;
            squadHeaderLabel.Text = "SQUAD ONLINE";
            squadHeaderLabel.Foreground = ForgeTheme.SuccessText;
            squadLobbyCountPill.Background = ForgeTheme.SuccessBg;
            squadLobbyCountPill.BorderBrush = ForgeTheme.SuccessBorder;
            if (squadLobbyCountPill.Child is TextBlock countLbl)
            {
                countLbl.Text = peers.Length == 1 ? "1 ACTIVE" : $"{peers.Length} ACTIVE";
                countLbl.Foreground = ForgeTheme.SuccessText;
            }
            squadLobbyMembersText.Text = string.Join("   ·   ", peers.Take(3).Select(ForgeSquadLobbyHelper.FormatMemberSummary));
            squadLobbyMembersText.Foreground = ForgeTheme.TextPrimary;
            ToolTip.SetTip(squadLobbyMembersText, string.Join("\n", peers.Select(m =>
                $"{ForgeSquadLobbyHelper.FormatMemberSummary(m)} · Director: {DiscordRpcClient.FormatDirectorLabel(m.DirectorMode)} · v{m.LauncherVersion}")));

            var hostCandidate = ForgeSquadLobbyHelper.ResolveHostCandidate(s, out bool hostAmbiguous);
            var localEnemyMask = s.Mode == "regular" ? "" : SquadFingerprint.EncodeEnemyMask(s.EnemySkin, s.SquidSkin);
            var matchTarget = hostCandidate != null &&
                              ForgeSquadLobbyHelper.NeedsMatch(hostCandidate, s.Mode, s.DeltaSquad, s.SquadMatchHash, s.OptionalModMask, s.BattleDirectorMode, s.HostTheaterPreset, localEnemyMask)
                ? hostCandidate
                : null;

            bool showHostPicker = peers.Length > 1 && (hostAmbiguous || !string.IsNullOrWhiteSpace(s.SelectedSquadHostKey));
            squadPickHostButton.IsVisible = showHostPicker;
            squadPickHostButton.IsEnabled = !s.ControlsLocked;
            if (showHostPicker)
            {
                squadPickHostButton.Content = hostCandidate == null ? "Pick Host ▾" : $"Host: {hostCandidate.Player} ▾";
                ToolTip.SetTip(squadPickHostButton, "Click to choose which online squadmate is your host");
            }

            if (hostAmbiguous)
            {
                squadMatchHostButton.IsVisible = false;
                squadSyncedPill.IsVisible = false;
                squadLobbyStrip.BorderBrush = ForgeTheme.InfoBorder;
            }
            else if (matchTarget != null)
            {
                squadMatchHostButton.IsVisible = true;
                squadMatchHostButton.IsEnabled = !s.ControlsLocked;
                squadSyncedPill.IsVisible = false;
                squadLobbyStrip.BorderBrush = ForgeTheme.ClonesAccent;
                ToolTip.SetTip(squadMatchHostButton,
                    $"Align Mode ({ForgeSquadLobbyHelper.FormatModeDisplay(matchTarget.Mode)}), enemy roster, theater, optional mods, and Battle Director ({DiscordRpcClient.FormatDirectorLabel(matchTarget.DirectorMode)}) to {matchTarget.Player}");
            }
            else
            {
                squadMatchHostButton.IsVisible = false;
                squadSyncedPill.IsVisible = true;
                squadLobbyStrip.BorderBrush = ForgeTheme.SuccessBorder;
            }
        }
        else
        {
            squadDot.Background = ForgeTheme.ClonesAccent;
            squadHeaderLabel.Text = "SQUAD LOADOUT CODE";
            squadHeaderLabel.Foreground = ForgeTheme.TextMuted;
            squadLobbyCountPill.Background = ForgeTheme.InfoBg;
            squadLobbyCountPill.BorderBrush = ForgeTheme.InfoBorder;
            if (squadLobbyCountPill.Child is TextBlock offlineLbl)
            {
                offlineLbl.Text = s.SquadSharingEnabled ? "SHAREABLE" : "OFFLINE READY";
                offlineLbl.Foreground = ForgeTheme.InfoText;
            }
            squadLobbyMembersText.Text = string.IsNullOrWhiteSpace(s.SquadLoadoutCode)
                ? "Copy & paste a zero-account squad code to align loadout before drop."
                : s.SquadLoadoutCode;
            squadLobbyMembersText.Foreground = ForgeTheme.TextSecondary;
            ToolTip.SetTip(squadLobbyMembersText, "Offline shareable Squad Loadout Code — encodes match hash, optional mod mask, faction, enemy roster, theater & Battle Director with zero account or IP data.");
            squadPickHostButton.IsVisible = false;
            squadMatchHostButton.IsVisible = false;
            squadSyncedPill.IsVisible = false;
            squadLobbyStrip.BorderBrush = ForgeTheme.BorderSubtle;
        }

        // Fixed-height Status & Progress Deck (also pulses indeterminately during pre-window HD2 launch staging!)
        if ((s.IsBusy || s.IsSessionRunning) && s.Progress is { } prog)
        {
            statusDot.Background = ForgeTheme.ClonesAccent;
            statusHeadline.Text = prog.Stage;
            statusDetail.Text = string.IsNullOrWhiteSpace(prog.SubStep) ? s.Detail : prog.SubStep;
            statusMetrics.Text = prog.FormatMetrics();
            statusMetrics.IsVisible = !string.IsNullOrWhiteSpace(statusMetrics.Text);
            homeProgress.IsVisible = true;
            homeProgress.IsIndeterminate = prog.IsIndeterminate || prog.Fraction == null;
            if (prog.Fraction is { } f) homeProgress.Value = f * 100d;
            homeProgress.Foreground = ForgeTheme.AccentForMode(s.Mode);
        }
        else
        {
            var dotTone = s.HeaderBadgeTone is ForgeHeroTone.Warning or ForgeHeroTone.Danger
                ? s.HeaderBadgeTone
                : s.PrimaryActionTone;
            statusDot.Background = ToneBrush(dotTone);
            statusHeadline.Text = s.Headline;
            statusDetail.Text = s.Detail;
            statusMetrics.IsVisible = false;
            homeProgress.IsVisible = false;
        }

        toastText.Text = s.ToastNotice ?? "";
        toastText.IsVisible = !string.IsNullOrWhiteSpace(s.ToastNotice);

        // Hero Primary Button
        heroButton.Content = s.PrimaryActionLabel;
        heroButton.IsEnabled = s.PrimaryActionEnabled;
        AutomationProperties.SetName(heroButton, s.PrimaryActionLabel);
        ApplyCtaTone(heroButton, s.PrimaryActionTone, s.Mode, s.PrimaryActionEnabled);

        if (!string.IsNullOrWhiteSpace(s.SecondaryActionLabel))
        {
            secondaryButton.Content = s.SecondaryActionLabel;
            AutomationProperties.SetName(secondaryButton, s.SecondaryActionLabel);
            secondaryButton.IsVisible = true;
            secondaryButton.IsEnabled = !s.IsBusy;
        }
        else
        {
            secondaryButton.IsVisible = false;
        }
    }

    static bool SameDrawerAction(ForgeHomeState shown, ForgeHomeState current) =>
        shown.HasInstallation == current.HasInstallation && shown.InstallRoot == current.InstallRoot &&
        shown.IsModeAppliedOnDisk == current.IsModeAppliedOnDisk && shown.Mode == current.Mode &&
        shown.Texture == current.Texture && shown.EnemySkin == current.EnemySkin &&
        shown.SquidSkin == current.SquidSkin && shown.DeltaSquad == current.DeltaSquad &&
        shown.Covenant == current.Covenant && shown.SizePreview == current.SizePreview;

    void RefreshCustomizeDrawer()
    {
        updatingControls = true;
        try
        {
            var s = host.GetHomeState();
            bool isRegular = string.Equals(s.Mode, "regular", StringComparison.OrdinalIgnoreCase);

            drawerTitle.Text = isRegular ? "Host Gameplay Rules" : s.Mode == "empire" ? "Customize Empire" : "Customize Clones";
            drawerSubtitle.Text = isRegular
                ? "Configure mission intensity when you host HellForge co-op."
                : "Auto-tuned for your GPU, with optional overrides below.";

            drawerPerfSection.IsVisible = !isRegular;
            drawerCockpitSection.IsVisible = !isRegular;
            drawerLegoCard.IsVisible = !isRegular;
            drawerVisualExtrasSection.IsVisible = !isRegular;
            advancedHeaderBorder.IsVisible = !isRegular;

            var activeDirector = ForgeDirectorConfig.NormalizeMode(s.BattleDirectorMode);
            foreach (var (id, pill) in directorPills)
            {
                bool on = string.Equals(activeDirector, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy;
            }
            directorDescLabel.Text = ForgeDirectorConfig.GetDescription(activeDirector);
            tacticalRadioToggle.IsChecked = s.TacticalRadioComms;
            tacticalRadioToggle.IsEnabled = !s.IsBusy;
            testRadioChimeButton.IsEnabled = !s.IsBusy && s.TacticalRadioComms;
            int activeRadioVol = ForgeDirectorConfig.RadioVolumePresets
                .OrderBy(p => Math.Abs(p.Pct - s.TacticalRadioVolumePct))
                .First().Pct;
            foreach (var (pct, pill) in radioVolumePills)
            {
                bool on = pct == activeRadioVol;
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy && s.TacticalRadioComms;
            }
            foreach (var (is1P, pill) in walkerViewPills)
            {
                bool on = s.WalkerStartFirstPerson == is1P;
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy;
            }
            int activeWalkerOp = ForgeDirectorConfig.WalkerOpacityPresets
                .OrderBy(p => Math.Abs(p.Pct - s.WalkerHudOpacityPct))
                .First().Pct;
            foreach (var (pct, pill) in walkerOpacityPills)
            {
                bool on = pct == activeWalkerOp;
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy;
            }
            int activeWalkerVk = walkerKeyPills.ContainsKey(s.WalkerToggleVk)
                ? s.WalkerToggleVk
                : HostMutatorConfig.DefaultWalkerToggleVk;
            foreach (var (vk, pill) in walkerKeyPills)
            {
                bool on = vk == activeWalkerVk;
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy;
            }
            var activeMelee = ForgeDirectorConfig.NormalizeMeleeWeapon(s.DedicatedMeleeWeapon);
            foreach (var (id, pill) in meleeWeaponPills)
            {
                bool on = string.Equals(activeMelee, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.IsBusy;
            }
            legoArcadeToggle.IsChecked = s.LegoArcadeEnabled;
            legoArcadeToggle.IsEnabled = !s.ControlsLocked;

            drawerHardwareText.Text = ForgeTacticalCopy.FormatHardwareDetectionLine(s.Hardware);
            autoTierToggle.IsChecked = s.AutoPerformanceTier;
            autoTierToggle.IsEnabled = !s.ControlsLocked;

            var activeConcreteTier = PerformanceTierAdvisor.NormalizeConcreteTier(
                s.AutoPerformanceTier ? PerformanceTierAdvisor.Auto : s.PerformanceTier,
                s.Hardware);

            foreach (var tier in PerformanceTierAdvisor.Tiers)
            {
                bool selected = string.Equals(activeConcreteTier, tier.Id, StringComparison.OrdinalIgnoreCase);
                bool isRecommended = string.Equals(s.Hardware.RecommendedTierId, tier.Id, StringComparison.OrdinalIgnoreCase);

                var row = tierRows[tier.Id];
                AutomationProperties.SetItemStatus(row, (selected, isRecommended) switch
                {
                    (true, true) => "Selected, Recommended",
                    (true, false) => "Selected",
                    (false, true) => "Recommended",
                    _ => ""
                });
                row.IsEnabled = !s.ControlsLocked;
                row.Background = selected ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                row.BorderBrush = selected ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                row.Opacity = s.ControlsLocked ? 0.6 : 1.0;

                var dot = tierDots[tier.Id];
                dot.Background = selected ? ForgeTheme.ClonesAccent : Brushes.Transparent;
                dot.BorderBrush = selected ? ForgeTheme.ClonesAccent : ForgeTheme.BorderStrong;

                var rec = tierRecPills[tier.Id];
                rec.IsVisible = isRecommended;
            }

            bool showAdv = isRegular || showingAdvanced;
            advancedHeaderLabel.Text = showAdv ? "Advanced ▾" : "Advanced ▸";
            AutomationProperties.SetItemStatus(advancedHeaderBorder, showAdv ? "Expanded" : "Collapsed");
            advancedHeaderBorder.BorderBrush = showAdv ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
            advancedBodyPanel.IsVisible = showAdv;

            foreach (var (id, pill) in enemyPills)
            {
                bool on = string.Equals(s.EnemySkin, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            foreach (var (id, pill) in squidPills)
            {
                bool on = string.Equals(s.SquidSkin, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            extrasHeaderLabel.IsVisible = s.Mode == "clonedivers";
            deltaRow.IsVisible = s.Mode == "clonedivers";
            deltaToggle.IsChecked = s.DeltaSquad;
            deltaToggle.IsEnabled = !s.ControlsLocked;

            bool isEmpireMode = string.Equals(s.Mode, "empire", StringComparison.OrdinalIgnoreCase);
            var d12PillLabel = isEmpireMode ? "L12 ULTRAKILL · Stormtrooper" : "L12 ULTRAKILL · Clone Wars";
            if (theaterPills.TryGetValue("clone-wars", out var d12Pill))
            {
                d12Pill.Content = d12PillLabel;
                AutomationProperties.SetName(d12Pill, d12PillLabel);
            }
            theaterDescLabel.Text = isEmpireMode
                ? "Difficulty 12 ('LEVEL 12: STORMTROOPER') unlocks a 2.79 km² map, 2–3k hybrid Imperial battalions, and delayed corpse cleanup when enabled."
                : "Difficulty 12 ('LEVEL 12: CLONE WARS') unlocks a 2.79 km² map, 2–3k hybrid Clone Wars battalions, and delayed corpse cleanup when enabled.";

            bool isUltrakillTheater = HostMutatorConfig.IsUltrakillTheater(s.HostTheaterPreset, s.HostChaosIntensity);
            foreach (var (id, pill) in theaterPills)
            {
                bool on = id == "clone-wars" ? isUltrakillTheater : !isUltrakillTheater;
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            foreach (var (id, pill) in chaosPills)
            {
                bool on = string.Equals(s.HostChaosIntensity, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            foreach (var (id, pill) in seafPills)
            {
                bool on = string.Equals(s.HostHeavySeaf, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            foreach (var (id, pill) in warPills)
            {
                bool on = string.Equals(s.GalacticWar, id, StringComparison.OrdinalIgnoreCase);
                pill.IsChecked = on;
                pill.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgCanvas;
                pill.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                pill.IsEnabled = !s.ControlsLocked;
            }

            corpseCleanupToggle.IsChecked = s.HostFasterCorpseCleanup;
            corpseCleanupToggle.IsEnabled = !s.ControlsLocked;

            var p = s.SizePreview;
            ShowSizePreview(drawerPreviewBox, drawerPreviewBadge, p);
            drawerPreviewDetail.Text = p.DetailText;

            // Smart single primary button (#1)
            string applyLabel;
            ForgeHeroTone applyTone;
            bool canApplyClick = !s.IsBusy;
            if (s.IsSessionRunning || !s.HasInstallation || s.IsModeAppliedOnDisk)
            {
                applyLabel = "Done";
                applyTone = ForgeHeroTone.Ready;
            }
            else if (!isRegular && p.DownloadBytes > 0)
            {
                applyLabel = $"Apply & Download (~{Pack.FormatBytes(p.DownloadBytes)})";
                applyTone = ForgeHeroTone.Action;
            }
            else
            {
                applyLabel = !isRegular && p.TotalFiles == 0 ? "Check & Apply" : "Apply Now";
                applyTone = ForgeHeroTone.Action;
            }

            shownDrawer = s;
            drawerApplyButton.Content = applyLabel;
            AutomationProperties.SetName(drawerApplyButton, applyLabel);
            drawerApplyButton.IsEnabled = canApplyClick;
            ApplyCtaTone(drawerApplyButton, applyTone, s.Mode, canApplyClick);
        }
        finally { updatingControls = false; }
    }

    void ClearSetupQr()
    {
        setupQrCard.IsVisible = false;
        setupQrImage.Source = null;
        currentQrBitmap?.Dispose();
        currentQrBitmap = null;
        lastQrRows = null;
    }

    void RevealSetupQr()
    {
        if (!setupQrCard.IsVisible || !setupStage2Panel.IsVisible) return;
        var available = setupViewport.Bounds.Height;
        if (available <= 0) return;
        setupQrImage.Width = setupQrImage.Height = Math.Clamp(Math.Floor(available) - 16, 96, 156);
        Dispatcher.UIThread.Post(() =>
        {
            if (setupQrImage.IsEffectivelyVisible) setupQrImage.BringIntoView();
        }, DispatcherPriority.Loaded);
    }

    void RefreshSetup(ForgeSetupState st)
    {
        if (st.Step != visibleSetupStep)
        {
            if (st.Step != 2) ClearSetupQr();
            setupViewport.ScrollToHome();
            visibleSetupStep = st.Step;
        }
        setupBackButton.IsEnabled = !st.IsBusy;
        stepper.IsVisible = !st.SyncOnly;
        setupHeadline.Text = st.Headline;
        setupDetail.Text = st.Detail;
        // Live sync instructions stay in the fixed progress card, even when the checklist scrolls.
        setupDetail.IsVisible = st.Step != 3 || !st.IsBusy || st.Progress?.SubStep != st.Detail;

        for (int i = 0; i < 4; i++)
        {
            int num = i + 1;
            bool done = num < st.Step || (num == 4 && st.PackReady);
            bool active = num == st.Step && !done;
            setupStepPills[i].Background = done ? ForgeTheme.SuccessBg : active ? ForgeTheme.InfoBg : ForgeTheme.BgElevated;
            setupStepPills[i].BorderBrush = done ? ForgeTheme.SuccessBorder : active ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
            setupStepLabels[i].Foreground = done ? ForgeTheme.SuccessText : active ? ForgeTheme.TextPrimary : ForgeTheme.TextMuted;
        }
        bool canReturnToDrivePicker = st.Step == 2 && !st.IsBusy && !st.GameCopyReady;
        setupStepPills[0].Cursor = canReturnToDrivePicker ? new Cursor(StandardCursorType.Hand) : Cursor.Default;

        setupStage1Panel.IsVisible = st.Step == 1;
        setupStage2Panel.IsVisible = st.Step == 2;
        setupStage3Panel.IsVisible = st.Step == 3;
        setupStage4Panel.IsVisible = st.Step is 1 or 4;

        if (st.Step == 1)
        {
            ApplyBadgeTone(setupSteamPill, setupSteamPillText, st.SteamReady ? "Steam: Signed in" : "Steam: Sign in required", st.SteamReady ? ForgeHeroTone.Ready : ForgeHeroTone.Warning);
            ApplyBadgeTone(setupSpacePill, setupSpacePillText, st.SpaceSummary, st.SpaceOk ? ForgeHeroTone.Ready : ForgeHeroTone.Warning);
            setupFolderDisplay.Text = "Install folder: " + st.InstallFolder;
            setupBrowseCustomButton.IsEnabled = !st.IsBusy;
            setupUseExistingButton.IsEnabled = !st.IsBusy;

            var currentRoots = st.Drives.Select(d => d.Root).ToHashSet(StringComparer.OrdinalIgnoreCase);
            foreach (var root in setupDriveCards.Keys.Where(root => !currentRoots.Contains(root)).ToArray())
            {
                setupDrivesList.Children.Remove(setupDriveCards[root]);
                setupDriveCards.Remove(root);
            }
            var driveIndex = 0;
            foreach (var d in st.Drives)
            {
                bool selected = string.Equals(d.Root, st.SelectedDriveRoot, StringComparison.OrdinalIgnoreCase);
                var bar = new ProgressBar
                {
                    Minimum = 0,
                    Maximum = 100,
                    Value = d.UsedFraction * 100d,
                    Height = 5,
                    CornerRadius = new CornerRadius(3),
                    Background = ForgeTheme.BgTrack,
                    Foreground = d.MeetsBudget ? ForgeTheme.ClonesAccent : ForgeTheme.Warning
                };
                var badgeText = !d.MeetsBudget ? (selected ? st.SpaceSummary : "CHECK SPACE") : d.IsRecommended ? "RECOMMENDED" : "OK";
                var badge = ForgeTheme.Pill(badgeText,
                    d.MeetsBudget ? (d.IsRecommended ? ForgeTheme.InfoBg : ForgeTheme.SuccessBg) : ForgeTheme.WarningBg,
                    d.MeetsBudget ? (d.IsRecommended ? ForgeTheme.InfoText : ForgeTheme.SuccessText) : ForgeTheme.WarningText,
                    d.MeetsBudget ? (d.IsRecommended ? ForgeTheme.InfoBorder : ForgeTheme.SuccessBorder) : ForgeTheme.WarningBorder, 10);

                var top = new Grid { ColumnDefinitions = new ColumnDefinitions("*,Auto"), ColumnSpacing = 8 };
                top.Children.Add(ForgeTheme.Label(
                    $"{d.Root.TrimEnd('\\', '/')} {(string.IsNullOrWhiteSpace(d.Label) ? "" : $"({d.Label})")}  ·  {Pack.FormatBytes(d.FreeBytes)} free of {Pack.FormatBytes(d.TotalBytes)}",
                    12.5, ForgeTheme.TextPrimary, FontWeight.SemiBold));
                Grid.SetColumn(badge, 1);
                top.Children.Add(badge);

                var rootCopy = d.Root;
                Task SelectDriveAsync()
                {
                    if (!host.GetSetupState().IsBusy) { UiSoundEffects.PlayButtonBlip(); host.SelectSetupDrive(rootCopy); }
                    return Task.CompletedTask;
                }
                if (!setupDriveCards.TryGetValue(d.Root, out var card))
                {
                    card = new ActionCardBorder(SelectDriveAsync)
                    {
                        CornerRadius = new CornerRadius(9),
                        Padding = new Thickness(12, 9),
                        Cursor = new Cursor(StandardCursorType.Hand)
                    };
                    setupDriveCards.Add(d.Root, card);
                    setupDrivesList.Children.Insert(driveIndex, card);
                }
                else if (setupDrivesList.Children.IndexOf(card) != driveIndex)
                    setupDrivesList.Children.Move(setupDrivesList.Children.IndexOf(card), driveIndex);
                driveIndex++;
                card.Background = selected ? ForgeTheme.BgSelected : ForgeTheme.BgSurface;
                card.BorderBrush = selected ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                card.BorderThickness = new Thickness(selected ? 2 : 1);
                card.IsEnabled = !st.IsBusy;
                card.Child = new StackPanel { Spacing = 6, Children = { top, bar } };
                AutomationProperties.SetName(card, $"Install drive {d.Root} — {Pack.FormatBytes(d.FreeBytes)} free — {badgeText}");
                AutomationProperties.SetItemStatus(card, selected ? "Selected" : "");
            }
        }

        if (st.Step == 2)
        {
            bool s0Done = st.HasInstallation && !st.ForgeUpgradeAvailable;
            bool s1Done = st.GameCopyReady;
            bool s2Done = st.GameCopyReady && !st.IsBusy;
            SetSubstepState(0, s0Done, !s0Done && st.IsBusy);
            SetSubstepState(1, s1Done, s0Done && !s1Done && st.IsBusy);
            SetSubstepState(2, s2Done, s0Done && s1Done && st.IsBusy);

            if (st.QrRows is { Length: > 0 } rows)
            {
                if (!ReferenceEquals(rows, lastQrRows))
                {
                    currentQrBitmap?.Dispose();
                    currentQrBitmap = ForgeTheme.RenderQrBitmap(rows, 210);
                    setupQrImage.Source = currentQrBitmap;
                    lastQrRows = rows;
                }
                if (!setupQrCard.IsVisible)
                {
                    setupQrCard.IsVisible = true;
                    RevealSetupQr();
                }
            }
            else ClearSetupQr();
            setupChangeDriveButton.IsVisible = canReturnToDrivePicker;
            setupChangeDriveButton.IsEnabled = canReturnToDrivePicker;
            setupOfficialFallbackButton.IsVisible = st.ShowOfficialFallback;
        }

        if (st.Step == 3)
        {
            var steps = st.AccountSync.Steps;
            for (int i = 0; i < Math.Min(5, steps.Count); i++)
            {
                var item = steps[i];
                syncStepTitles[i].Text = item.Title;
                syncStepSubtitles[i].Text = item.Subtitle;
                syncStepCards[i].Background = item.Active ? ForgeTheme.BgSelected : item.Completed ? ForgeTheme.SuccessBg : ForgeTheme.BgSurface;
                syncStepCards[i].BorderBrush = item.Active ? ForgeTheme.ClonesAccent : item.Completed ? ForgeTheme.SuccessBorder : ForgeTheme.BorderSubtle;
                syncStepBadges[i].Background = item.Completed ? ForgeTheme.Success : item.Active ? ForgeTheme.CtaBlue : ForgeTheme.BgPill;
                syncStepBadges[i].BorderBrush = item.Completed ? ForgeTheme.Success : item.Active ? ForgeTheme.ClonesAccent : ForgeTheme.BorderStrong;
                syncStepBadgeTexts[i].Text = item.Completed ? "✓" : item.Number.ToString();
                syncStepBadgeTexts[i].Foreground = item.Completed ? ForgeTheme.TextOnAccent : ForgeTheme.TextPrimary;
            }
        }

        if (st.Step is 1 or 4)
        {
            var size = !st.PendingSizeKnown ? "Estimating download…"
                : st.PendingDownloadBytes > 0 ? $"~{Pack.FormatBytes(st.PendingDownloadBytes)} download"
                : "Verify local files";
            setupStep4ModeText.Text = $"Texture quality · {size} · {st.SelectedModeSummary}";
            setupStep4ConsentBox.IsVisible = st.Step == 4;
            foreach (var (id, btn) in setupStep4TextureButtons)
            {
                bool on = string.Equals(st.SelectedTexture, id, StringComparison.OrdinalIgnoreCase);
                AutomationProperties.SetItemStatus(btn, on ? "Selected" : "");
                btn.Background = on ? ForgeTheme.BgSelected : ForgeTheme.BgElevated;
                btn.BorderBrush = on ? ForgeTheme.ClonesAccent : ForgeTheme.BorderSubtle;
                btn.IsEnabled = !st.IsBusy;
            }
            setupStep4ConsentText.Text = !st.PendingSizeKnown
                ? "Setup checks local files and estimates your download before fetching missing assets."
                : st.PendingDownloadBytes > 0
                    ? $"Pack download ~{Pack.FormatBytes(st.PendingDownloadBytes)} ({st.PendingCachedFiles} local files reused). Downloads resume safely if paused."
                    : "Setup verifies local files and downloads missing assets automatically.";
        }

        if (st.IsBusy && st.Progress is { } p)
        {
            setupProgressCard.IsVisible = true;
            setupProgressStage.Text = string.IsNullOrWhiteSpace(p.SubStep) ? p.Stage : $"{p.Stage} — {p.SubStep}";
            setupProgressMetrics.Text = p.FormatMetrics();
            setupProgressBar.IsIndeterminate = p.IsIndeterminate || p.Fraction == null;
            if (p.Fraction is { } frac) setupProgressBar.Value = frac * 100d;
        }
        else
        {
            setupProgressCard.IsVisible = false;
        }

        setupPrimaryButton.Content = st.PrimaryActionLabel;
        AutomationProperties.SetName(setupPrimaryButton, st.PrimaryActionLabel);
        setupPrimaryButton.IsEnabled = st.PrimaryActionEnabled;
        ApplyCtaTone(setupPrimaryButton, ForgeHeroTone.Action, "clonedivers", st.PrimaryActionEnabled);

        setupSkipSyncButton.IsVisible = st.Step == 3 && st.CanSkipAccountSync;
        setupSkipSyncButton.IsEnabled = !st.IsBusy && st.CanSkipAccountSync;

        setupCancelWorkButton.IsVisible = st.IsBusy && st.CanCancel;
        setupCancelWorkButton.IsEnabled = st.IsBusy && st.CanCancel;
    }

    void SetSubstepState(int index, bool done, bool active)
    {
        setupSubstepDots[index].Background = done ? ForgeTheme.Success : active ? ForgeTheme.ClonesAccent : ForgeTheme.BorderStrong;
        setupSubstepTexts[index].Foreground = done ? ForgeTheme.SuccessText : active ? ForgeTheme.TextPrimary : ForgeTheme.TextSecondary;
    }

    static IBrush ToneBrush(ForgeHeroTone tone) => tone switch
    {
        ForgeHeroTone.Ready => ForgeTheme.Success,
        ForgeHeroTone.Running => ForgeTheme.ClonesAccent,
        ForgeHeroTone.Warning => ForgeTheme.Warning,
        ForgeHeroTone.Danger => ForgeTheme.Danger,
        ForgeHeroTone.Action => ForgeTheme.CtaPrimary,
        _ => ForgeTheme.TextMuted
    };

    static void ApplyBadgeTone(Border badge, TextBlock text, string label, ForgeHeroTone tone)
    {
        text.Text = label;
        (badge.Background, badge.BorderBrush, text.Foreground) = tone switch
        {
            ForgeHeroTone.Ready => (ForgeTheme.SuccessBg, ForgeTheme.SuccessBorder, ForgeTheme.SuccessText),
            ForgeHeroTone.Running => (ForgeTheme.InfoBg, ForgeTheme.InfoBorder, ForgeTheme.InfoText),
            ForgeHeroTone.Warning or ForgeHeroTone.Action => (ForgeTheme.WarningBg, ForgeTheme.WarningBorder, ForgeTheme.WarningText),
            ForgeHeroTone.Danger => (ForgeTheme.DangerBg, ForgeTheme.DangerBorder, ForgeTheme.DangerText),
            _ => (ForgeTheme.BgElevated, ForgeTheme.BorderSubtle, ForgeTheme.TextSecondary)
        };
    }

    static void ApplyCtaTone(Button button, ForgeHeroTone tone, string mode, bool enabled)
    {
        string? activeClass = null;
        if (!enabled)
        {
            button.Background = ForgeTheme.BgElevated;
            button.Foreground = ForgeTheme.TextMuted;
        }
        else if (tone == ForgeHeroTone.Danger)
        {
            button.Background = ForgeTheme.CtaDanger;
            button.Foreground = ForgeTheme.TextPrimary;
            activeClass = "cta-danger";
        }
        else if (tone == ForgeHeroTone.Running)
        {
            button.Background = ForgeTheme.CtaBlue;
            button.Foreground = ForgeTheme.TextPrimary;
            activeClass = "cta-blue";
        }
        else if (tone == ForgeHeroTone.Ready)
        {
            bool empire = mode == "empire";
            button.Background = empire ? ForgeTheme.EmpireAccent : mode == "clonedivers" ? ForgeTheme.CtaPrimary : ForgeTheme.RegularAccent;
            button.Foreground = empire ? ForgeTheme.TextPrimary : ForgeTheme.TextOnAccent;
            activeClass = empire ? "cta-empire" : "cta-amber";
        }
        else
        {
            button.Background = ForgeTheme.CtaPrimary;
            button.Foreground = ForgeTheme.TextOnAccent;
            activeClass = "cta-amber";
        }

        foreach (var cls in new[] { "cta-amber", "cta-empire", "cta-blue", "cta-danger" })
            button.Classes.Set(cls, cls == activeClass);
    }

    /// <summary>Renders crisp visual QA PNGs at 1.0x, 1.5x, and 2.0x DPI without touching real game/Forge folders.</summary>
    public async Task RenderSnapshotAsync(string outputDir, string namePrefix, double[]? scales = null)
    {
        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Loaded);
        await Task.Delay(140);
        Measure(new Size(Width, Height));
        Arrange(new Rect(0, 0, Width, Height));
        UpdateLayout();
        Directory.CreateDirectory(outputDir);
        foreach (var scale in scales ?? [1.0, 1.5, 2.0])
        {
            int pxW = (int)Math.Ceiling(Bounds.Width * scale);
            int pxH = (int)Math.Ceiling(Bounds.Height * scale);
            if (pxW <= 0 || pxH <= 0) { pxW = (int)Math.Ceiling(Width * scale); pxH = (int)Math.Ceiling(Height * scale); }
            using var bitmap = new RenderTargetBitmap(new PixelSize(pxW, pxH), new Vector(96 * scale, 96 * scale));
            bitmap.Render(this);
            var tag = scale == 1.0 ? "100pct" : $"{(int)(scale * 100)}pct";
            bitmap.Save(Path.Combine(outputDir, $"{namePrefix}-{tag}.png"));
        }
    }

    sealed class ActionCardBorder : Border
    {
        readonly Func<Task> onInvoke;
        bool spacePressed, enterPressed;
        IPointer? pendingPointer;
        Avalonia.Point pressOrigin;
        int generation;
        public int Generation => Volatile.Read(ref generation);

        void InvalidatePendingActions()
        {
            spacePressed = enterPressed = false;
            pendingPointer = null;
            Interlocked.Increment(ref generation);
        }

        void TrackPresentation(object? sender, AvaloniaPropertyChangedEventArgs e)
        {
            if (e.Property == IsVisibleProperty || e.Property == IsEffectivelyEnabledProperty) InvalidatePendingActions();
        }

        public ActionCardBorder(Func<Task> onInvoke)
        {
            this.onInvoke = onInvoke;
            Focusable = true;
            // A separate adorner can lag a scrolling card. Draw its outline
            // inside the card so it moves and clips with the focused control.
            FocusAdorner = null;
            GotFocus += (_, _) => BoxShadow = FocusOutline;

            // Let the surrounding ScrollViewer take a drag. A press alone
            // must never save a preset, toggle Advanced or select a drive.
            bool IsTap(PointerEventArgs e)
            {
                var movement = e.GetPosition(null) - pressOrigin;
                return Math.Abs(movement.X) <= 6 && Math.Abs(movement.Y) <= 6 &&
                       new Rect(Bounds.Size).Contains(e.GetPosition(this));
            }
            PointerPressed += (_, e) =>
            {
                pendingPointer = IsEffectivelyEnabled && IsVisible &&
                    e.GetCurrentPoint(this).Properties.PointerUpdateKind == PointerUpdateKind.LeftButtonPressed
                    ? e.Pointer : null;
                pressOrigin = e.GetPosition(null);
            };
            PointerMoved += (_, e) =>
            {
                if (pendingPointer == e.Pointer && !IsTap(e)) pendingPointer = null;
            };
            PointerExited += (_, e) => { if (pendingPointer == e.Pointer) pendingPointer = null; };
            PointerCaptureLost += (_, e) => { if (pendingPointer == e.Pointer) pendingPointer = null; };
            PointerReleased += async (_, e) =>
            {
                if (pendingPointer != e.Pointer) return;
                pendingPointer = null;
                if (e.InitialPressMouseButton != MouseButton.Left || !IsEffectivelyEnabled || !IsVisible || !IsTap(e)) return;
                e.Handled = true;
                await onInvoke();
            };
            KeyDown += async (_, e) =>
            {
                if (!IsEffectivelyEnabled || e.KeyModifiers != KeyModifiers.None || e.Key is not (Key.Enter or Key.Space)) return;
                e.Handled = true;
                if (e.Key == Key.Space) { spacePressed = true; return; }
                // Enter activates on press. Auto-repeat must not toggle Advanced
                // or reapply a drive or tier until the user releases the key.
                if (enterPressed) return;
                enterPressed = true;
                await onInvoke();
            };
            KeyUp += async (_, e) =>
            {
                if (e.Key == Key.Enter) { enterPressed = false; return; }
                if (e.Key != Key.Space) return;
                var invoke = spacePressed && IsEffectivelyEnabled && e.KeyModifiers == KeyModifiers.None;
                spacePressed = false;
                if (!invoke) return;
                e.Handled = true;
                await onInvoke();
            };
            LostFocus += (_, _) =>
            {
                spacePressed = enterPressed = false;
                BoxShadow = default;
            };
            // Hidden panes can remain enabled, and a close/reopen can reuse the same
            // control before the automation callback reaches the UI thread.
            PropertyChanged += TrackPresentation;
            Visual[] ancestors = [];
            AttachedToVisualTree += (_, _) =>
            {
                ancestors = this.GetVisualAncestors().ToArray();
                foreach (var parent in ancestors) parent.PropertyChanged += TrackPresentation;
                InvalidatePendingActions();
            };
            DetachedFromVisualTree += (_, _) =>
            {
                foreach (var parent in ancestors) parent.PropertyChanged -= TrackPresentation;
                ancestors = [];
                InvalidatePendingActions();
            };
        }
        static readonly Avalonia.Media.BoxShadows FocusOutline = new(new Avalonia.Media.BoxShadow
        {
            IsInset = true, Color = Avalonia.Media.Colors.White, Spread = 4
        });

        protected override AutomationPeer OnCreateAutomationPeer() => new ActionCardBorderPeer(this, onInvoke);
    }

    sealed class ActionCardBorderPeer(ActionCardBorder owner, Func<Task> onInvoke) : ControlAutomationPeer(owner), IInvokeProvider
    {
        protected override AutomationControlType GetAutomationControlTypeCore() => AutomationControlType.Button;
        protected override bool IsContentElementCore() => true;
        protected override bool IsControlElementCore() => true;
        public void Invoke()
        {
            var issued = owner.Generation;
            Dispatcher.UIThread.Post(async () =>
            {
                if (issued == owner.Generation && owner.IsEffectivelyEnabled && owner.IsEffectivelyVisible &&
                    TopLevel.GetTopLevel(owner) != null) await onInvoke();
            });
        }
    }
}
