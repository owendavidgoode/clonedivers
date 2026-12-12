using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Input;
using Avalonia.Threading;
using Avalonia.VisualTree;
using Clonedivers.Ui;
using Button = Avalonia.Controls.Button;
using Key = Avalonia.Input.Key;

namespace Clonedivers.Tests;

// Dedicated startup object for the isolated, offline visual suite. Never switch desktops.
internal static class LauncherUiFixture
{
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint id);
    [DllImport("user32", CharSet = CharSet.Unicode)]
    static extern bool GetUserObjectInformation(IntPtr handle, int index, StringBuilder result, int size, out int needed);

    static int count, failed;

    static void Check(bool success, string text)
    {
        count++;
        if (!success) failed++;
        Console.WriteLine($"{(success ? "PASS" : "FAIL")} {text}");
    }

    [STAThread]
    static int Main()
    {
        var name = new StringBuilder(256);
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()), 2, name, 512, out _) ||
            !name.ToString().StartsWith("ClonediversFixtures-", StringComparison.Ordinal))
            return 4;
        var output = Environment.GetEnvironmentVariable("CLONEDIVERS_UI_FIXTURE");
        if (string.IsNullOrEmpty(output) || !Directory.Exists(output)) return 5;
        UiSoundEffects.Enabled = false;
        UiSoundEffects.CustomPlaybackHandler = (_, _) => { };
        var preview = new PreviewForgeHost("home-clones");
        return ForgeAvaloniaApp.RunDesktop([], () => new ForgeShellWindow(preview), window =>
        {
            window.Opened += async (_, _) =>
            {
                try
                {
                    await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Loaded);
                    var prefs = Path.Combine(output, "preferences.json");
                    new HellForgePreferences { SoundEffectsEnabled = false, DiscordRpcEnabled = false,
                        MinimizeToTray = false, AutoPerformanceTier = false, PerformanceTier = PerformanceTierAdvisor.Low512,
                        Texture = "reduced512" }.Save(prefs);
                    var reopened = HellForgePreferences.Load(prefs);
                    Check(!reopened.SoundEffectsEnabled && !reopened.DiscordRpcEnabled && !reopened.MinimizeToTray &&
                        !reopened.AutoPerformanceTier && reopened.PerformanceTier == PerformanceTierAdvisor.Low512,
                        "temporary preferences preserve mute, integrations and manual tier after reopening");
                    await Exercise(window, preview);
                    await DelayedSettings();
                    await AccessibleSelections();
                    StaleDrawerActions();
                    await Highlights();
                    await SessionTransitions();
                    await SynchronousShutdown();
                    LauncherLoopbackFixture.WindowsStatus(Check);
                    await Render(output);
                    AccessibilityIntegrationTests.Keyboard(Check);
                    await Task.Run(async () =>
                    {
                        await AccessibilityIntegrationTests.Discord(Check);
                        TelemetryTests.Run(output, Check);
                        await LauncherLoopbackFixture.Services(output, Check);
                    });
                }
                catch (Exception e)
                {
                    Console.Error.WriteLine(e);
                    failed++;
                }
                Console.WriteLine($"Launcher fixture checks={count} failures={failed}");
                ((IClassicDesktopStyleApplicationLifetime)Avalonia.Application.Current!.ApplicationLifetime!)
                    .Shutdown(failed == 0 ? 0 : 1);
            };
        });
    }

    static T Field<T>(ForgeShellWindow w, string name) =>
        (T)typeof(ForgeShellWindow).GetField(name, BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(w)!;

    static async Task Exercise(ForgeShellWindow w, PreviewForgeHost host)
    {
        var dpi = GetDpiForWindow(w.TryGetPlatformHandle()!.Handle);
        Check(dpi > 0 && Math.Abs(w.RenderScaling * 96 - dpi) < 1,
            $"native window DPI {dpi} agrees with Avalonia scale {w.RenderScaling}");
        var settings = Field<Button>(w, "settingsButton");
        var customize = Field<Button>(w, "customizeOpenButton");
        var mute = Field<Button>(w, "muteButton");
        var hero = Field<Button>(w, "heroButton");
        void Click(Button button) => button.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
        Click(mute);
        await host.SetPerformanceTierAsync(PerformanceTierAdvisor.Low512);
        foreach (var mode in new[] { "empire", "regular", "clonedivers" })
        {
            await host.SelectModeAsync(mode);
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            var state = host.GetHomeState();
            Check(state.Mode == mode && !state.SoundEffectsEnabled && state.PerformanceTier == PerformanceTierAdvisor.Low512,
                $"{mode} preserves muted preview and manually selected tier");
        }
        host.SetDiscordRpcEnabled(false);
        host.SetMinimizeToTray(false);
        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
        typeof(ForgeShellWindow).GetMethod("HideToTray", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(w, null);
        Check(hero.IsEffectivelyEnabled && w.IsVisible && w.ShowInTaskbar, "absent tray leaves primary action available");
        foreach (var (button, key) in new[] { (settings, "settingsOverlay"), (customize, "customizeOverlay") })
        {
            button.Focus(NavigationMethod.Tab);
            Check(button.IsFocused, $"{key} opener receives keyboard focus");
            Click(button);
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            var overlay = Field<Avalonia.Controls.Grid>(w, key);
            Check(overlay.IsVisible && overlay.IsKeyboardFocusWithin && !hero.IsEffectivelyEnabled,
                $"{key} owns focus and blocks the background play action");
            Check(KeyboardNavigation.GetTabNavigation(overlay) == KeyboardNavigationMode.Cycle,
                $"{key} cycles keyboard navigation");
            var close = overlay.GetVisualDescendants().OfType<Button>().First(b => b.Content as string == "✕");
            Check(!string.IsNullOrWhiteSpace(AutomationProperties.GetName(close)), $"{key} close icon is labeled");
            foreach (var direction in new[] { NavigationDirection.Next, NavigationDirection.Previous })
            {
                var seen = new HashSet<IInputElement>();
                IInputElement? cursor = close;
                while (cursor is not null && seen.Add(cursor) && seen.Count <= 200)
                {
                    if (cursor is not Visual v || !overlay.IsVisualAncestorOf(v)) break;
                    cursor = KeyboardNavigationHandler.GetNext(cursor, direction);
                }
                Check(cursor == close && seen.Count >= 2, $"{key} {direction} returns to close after {seen.Count} controls");
            }
            var request = new ForgeConfirmRequest("Confirm change", string.Join(" ", Enumerable.Repeat("Review this setting.", 150)));
            var task = (Task<bool>)typeof(ForgeShellWindow).GetMethod("ShowConfirmOverlayAsync",
                BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(w, [request])!;
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            var ok = Field<Button>(w, "confirmOkButton");
            var position = ok.TranslatePoint(default, w);
            Check(ok.IsFocused && !overlay.IsEffectivelyEnabled && position is { } top &&
                  top.Y >= 0 && top.Y + ok.Bounds.Height <= w.Bounds.Height, "long confirmation keeps actions visible");
            Check(w.HandleShortcutKey(Key.Escape) && !await task && overlay.IsKeyboardFocusWithin,
                $"{key} regains focus on nested cancellation");
            Check(w.HandleShortcutKey(Key.Escape) && button.IsFocused && hero.IsEffectivelyEnabled,
                $"{key} restores focus to its opener");
        }
    }

    public class OfflineHost : DispatchProxy
    {
        readonly PreviewForgeHost preview = new();
        public int PrimaryActions, SecondaryActions, Disposals;
        public int Applies, Accepts, Dismissals;
        public ForgeHomeState? State;
        public Task<ForgeDiagnosticsState>? Diagnostics;
        public bool SimulateClose, AllowClose;
        public TaskCompletionSource ShutdownDone { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public TaskCompletionSource ActionDone { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public TaskCompletionSource<WhatsNewResult> Held { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        protected override object? Invoke(MethodInfo? method, object?[]? args)
        {
            if (method!.Name == nameof(IForgeUiHost.GetDiagnosticsAsync) && Diagnostics != null) return Diagnostics;
            if (method.Name == nameof(IForgeUiHost.GetHomeState) && State != null) return State;
            if (method.Name == "get_IsPreview" && SimulateClose) return false;
            if (method.Name == nameof(IForgeUiHost.CanClose) && SimulateClose)
            {
                args![0] = AllowClose ? null : "Wait for the game window.";
                return AllowClose;
            }
            if (method.Name == nameof(IForgeUiHost.DisposeAsync) && SimulateClose)
            {
                Disposals++;
                return new ValueTask(ShutdownDone.Task);
            }
            if (method.Name == nameof(IForgeUiHost.TriggerSecondaryActionAsync))
            {
                SecondaryActions++;
                return ActionDone.Task;
            }
            if (method.Name == nameof(IForgeUiHost.ApplyCustomizationNowAsync)) { Applies++; return Task.CompletedTask; }
            if (method.Name == nameof(IForgeUiHost.AcceptStepDownAsync)) { Accepts++; return Task.CompletedTask; }
            if (method.Name == nameof(IForgeUiHost.DismissStepDownBanner)) { Dismissals++; return null; }
            if (method.Name == nameof(IForgeUiHost.TriggerPrimaryActionAsync))
            {
                PrimaryActions++;
                return ActionDone.Task;
            }
            if (method.Name != nameof(IForgeUiHost.FetchWhatsNewAsync)) return method.Invoke(preview, args);
            return (string?)args![0] == "1.1.1" ? Held.Task :
                Task.FromException<WhatsNewResult>(new HttpRequestException("offline fixture"));
        }
    }

    static async Task SynchronousShutdown()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var w = new ForgeShellWindow(host);
        try
        {
            w.Show();
            proxy.SimulateClose = proxy.AllowClose = true;
            proxy.ShutdownDone.SetResult();
            w.Close();
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(!w.IsVisible && proxy.Disposals == 1, "idle launcher closes when disposal completes synchronously");
        }
        finally
        {
            proxy.SimulateClose = false;
            if (w.IsVisible) w.Close();
        }
    }

    static async Task SessionTransitions()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var launching = new PreviewForgeHost("launching").GetHomeState();
        var active = new PreviewForgeHost("running").GetHomeState();
        Check(ForgeShellWindow.TrayStatus(launching).Contains("Launching") &&
              ForgeShellWindow.TrayStatus(active).Contains("Session Running") &&
              ForgeShellWindow.TrayStatus(host.GetHomeState()) == "Clonedivers",
              "tray text returns to idle after terminal status");
        proxy.State = launching;
        var w = new ForgeShellWindow(host);
        try
        {
            w.Show();
            const BindingFlags priv = BindingFlags.Instance | BindingFlags.NonPublic;
            var menu = new NativeMenuItem("End Session");
            typeof(ForgeShellWindow).GetField("trayEndSessionItem", priv)!.SetValue(w, menu);
            void Refresh() => typeof(ForgeShellWindow).GetMethod("RefreshAll", priv)!.Invoke(w, null);
            Refresh();
            var secondary = Field<Button>(w, "secondaryButton");
            Check(menu.IsEnabled && menu.Header == ForgeTacticalCopy.CancelLaunchButton &&
                  secondary.IsVisible && Field<Avalonia.Controls.ProgressBar>(w, "homeProgress").IsVisible,
                  "pending launch presents Cancel Launch and progress");
            proxy.ActionDone.SetResult();
            await w.HandleTraySessionActionAsync();
            Check(proxy.SecondaryActions == 1 && proxy.PrimaryActions == 0, "tray can cancel pending launch");
            proxy.State = active;
            secondary.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            Check(proxy.SecondaryActions == 1, "stale Cancel Launch click cannot run a different secondary action");
            await w.HandleTraySessionActionAsync();
            Check(proxy.PrimaryActions == 0, "stale tray Cancel Launch cannot end a new session");
            Refresh();
            Check(menu.IsEnabled && menu.Header == "End Session" && !secondary.IsVisible &&
                  !Field<Avalonia.Controls.ProgressBar>(w, "homeProgress").IsVisible, "active game clears launch progress");
            await (Task)typeof(ForgeShellWindow).GetMethod("DispatchTraySessionActionAsync", priv)!
                .Invoke(w, [ForgeTacticalCopy.CancelLaunchButton])!;
            Check(proxy.PrimaryActions == 0, "posted cancellation is discarded after tray label changes");
            int before = proxy.PrimaryActions;
            await w.HandleTraySessionActionAsync();
            Check(proxy.PrimaryActions == before + 1, "active tray ends session");
            proxy.State = active with { IsBusy = true };
            Refresh();
            Check(!menu.IsEnabled, "tray action disabled while busy");
            w.Height = 460;
            const string failure = "The last game session ended unexpectedly. Check Diagnostics before playing again.";
            proxy.State = new PreviewForgeHost("home-clones").GetHomeState() with { ToastNotice = failure };
            Refresh();
            Check(!menu.IsEnabled && w.IsVisible && w.ShowInTaskbar, "session end restores launcher access");
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            var notice = Field<TextBlock>(w, "toastText");
            var viewport = notice.GetVisualAncestors().OfType<ScrollViewer>().First();
            var y = notice.TranslatePoint(default, viewport)?.Y;
            Check(notice.IsEffectivelyVisible && notice.Text == failure && y >= 0 &&
                  y + notice.Bounds.Height <= viewport.Bounds.Height + 1,
                  $"compact session failure notice remains visible {y}+{notice.Bounds.Height}/{viewport.Bounds.Height}");
            proxy.SimulateClose = true;
            int cancelled = 0, closed = 0;
            Task CloseAttempt() => w.HandleClosingCoreAsync(() => cancelled++, () => closed++);
            await CloseAttempt();
            Check(cancelled == 1 && proxy.Disposals == 0, "launch guard declines close before disposal");
            proxy.AllowClose = true;
            var first = CloseAttempt();
            await CloseAttempt();
            Check(cancelled == 3 && proxy.Disposals == 1 && closed == 0, "second close cannot bypass pending disposal");
            proxy.ShutdownDone.SetResult();
            await first;
            await CloseAttempt();
            Check(closed == 1 && proxy.Disposals == 1, "one final close after completed cleanup");
        }
        finally { proxy.SimulateClose = false; w.Close(); }
    }

    static void StaleDrawerActions()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var home = new PreviewForgeHost("home-clones").GetHomeState() with
        {
            HasInstallation = true, IsModeAppliedOnDisk = true,
            StepDownBanner = new("Memory pressure", "high", "High", "Try High")
        };
        proxy.State = home;
        var w = new ForgeShellWindow(host);
        try
        {
            w.Show();
            void Click(string id) => Field<Button>(w, id).RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            void Refresh() => typeof(ForgeShellWindow).GetMethod("RefreshAll", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(w, null);
            Refresh();
            proxy.State = home with { StepDownBanner = new("Memory pressure", "balanced", "Balanced", "Try Balanced") };
            Click("stepDownAcceptButton");
            Click("stepDownDismissButton");
            Check(proxy.Accepts == 0 && proxy.Dismissals == 0, "stale advisory cannot accept or dismiss a revised tier");
            Refresh();
            Click("stepDownAcceptButton");
            Check(proxy.Accepts == 1, "visible recommendation can be accepted");
            Click("customizeOpenButton");
            Check(Field<Button>(w, "drawerApplyButton").Content?.ToString() == "Done", "applied mode shows Done");
            var pending = home with { IsModeAppliedOnDisk = false, SizePreview = PackSizeEstimator.Estimate(false, null, []) };
            proxy.State = pending;
            Click("drawerApplyButton");
            Check(proxy.Applies == 0 && w.IsCustomizeOpen, "Done cannot start an unseen Apply");
            Refresh();
            var badge = Field<TextBlock>(w, "drawerPreviewBadge");
            Check(!Equals(badge.Foreground, ForgeTheme.SuccessText) &&
                Equals(Field<TextBlock>(w, "customizeSizePillText").Foreground, badge.Foreground),
                "unknown size is consistent across both surfaces and never marked cached");
            proxy.State = pending with { SizePreview = new(false, 42, 21, 21, 2, 1, 1, false, "Resume: 21 B", "Partial") };
            Click("drawerApplyButton");
            Check(proxy.Applies == 0 && w.IsCustomizeOpen, "changed amount requires the new action to be shown");
            Refresh();
            Check(Equals(badge.Foreground, ForgeTheme.InfoText) &&
                Equals(Field<TextBlock>(w, "customizeSizePillText").Foreground, badge.Foreground),
                "resumable download has matching status in both places");
            Click("drawerApplyButton");
            Check(proxy.Applies == 1 && !w.IsCustomizeOpen, "updated download applies exactly once and closes the drawer");
        }
        finally { w.Close(); }
    }

    static async Task AccessibleSelections()
    {
        static string Status(Avalonia.Controls.Control control) =>
            Avalonia.Automation.Peers.ControlAutomationPeer.CreatePeerForElement(control)?.GetItemStatus() ?? "";
        static bool Chosen(Avalonia.Controls.Control control) => Status(control).StartsWith("Selected", StringComparison.Ordinal);
        foreach (var scenario in new[] { "setup-step1", "setup-step4-pack", "home-clones" })
        {
            var host = new PreviewForgeHost(scenario);
            var w = new ForgeShellWindow(host, host.InitialOverlay);
            try
            {
                w.Show();
                await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                if (scenario == "setup-step1")
                {
                    var list = Field<StackPanel>(w, "setupDrivesList");
                    var drives = host.GetSetupState().Drives;
                    foreach (var drive in drives)
                    {
                        host.SelectSetupDrive(drive.Root);
                        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                        Check(list.Children.Count(Chosen) == 1 && Chosen(list.Children[Array.IndexOf(drives.ToArray(), drive)]),
                            $"setup drive {drive.Root} exposes its current selection");
                    }
                }
                else if (scenario == "setup-step4-pack")
                {
                    var buttons = Field<Dictionary<string, Button>>(w, "setupStep4TextureButtons");
                    foreach (var key in buttons.Keys)
                    {
                        await host.SetSetupTextureAsync(key);
                        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                        Check(buttons.Values.Count(Chosen) == 1 && Chosen(buttons[key]), $"first-run texture {key} exposes its current selection");
                    }
                }
                else
                {
                    var modes = Field<Dictionary<string, Button>>(w, "modeButtons");
                    foreach (var key in new[] { "empire", "regular", "clonedivers" })
                    {
                        await host.SelectModeAsync(key);
                        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                        Check(modes.Values.Count(Chosen) == 1 && Chosen(modes[key]), $"mode {key} exposes its current selection");
                    }
                    Field<Button>(w, "customizeOpenButton").RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
                    var rows = Field<Dictionary<string, Border>>(w, "tierRows");
                    foreach (var key in rows.Keys)
                    {
                        await host.SetPerformanceTierAsync(key);
                        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                        Check(rows.Values.Count(Chosen) == 1 && Chosen(rows[key]), $"manual performance tier {key} exposes its current selection");
                    }
                    var recommended = host.GetHomeState().Hardware.RecommendedTierId;
                    Check(rows.Values.Count(r => Status(r).Contains("Recommended")) == 1 &&
                        Status(rows[recommended]).Contains("Recommended"), "recommendation is exposed independently of the manual tier");
                }
            }
            finally { w.Close(); }
        }
    }


    static async Task DelayedSettings()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var diag = await host.GetDiagnosticsAsync();
        var w = new ForgeShellWindow(host);
        try
        {
            w.Show();
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            var mute = Field<Button>(w, "muteButton");
            var opener = Field<Button>(w, "settingsButton");
            var sound = Field<Avalonia.Controls.CheckBox>(w, "settingsSfxCheck");
            var discord = Field<Avalonia.Controls.CheckBox>(w, "settingsDiscordCheck");
            var tray = Field<Avalonia.Controls.CheckBox>(w, "settingsTrayCheck");
            var state = Field<TextBlock>(w, "settingsInstallPath");
            var sync = Field<Button>(w, "settingsSyncAccountButton");
            var copy = Field<Button>(w, "settingsCopyReportButton");
            void Click(Button b) => b.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            void Open(TaskCompletionSource<ForgeDiagnosticsState> request)
            {
                proxy.Diagnostics = request.Task;
                opener.Focus(NavigationMethod.Tab);
                Click(opener);
            }
            var first = new TaskCompletionSource<ForgeDiagnosticsState>();
            var second = new TaskCompletionSource<ForgeDiagnosticsState>();
            Check(AutomationProperties.GetName(mute)!.Contains("Mute sound effects"), "mute action is available to assistive technology");
            Open(first);
            Check(!discord.IsEnabled && !sync.IsEnabled && !copy.IsEnabled && sound.IsChecked == host.GetHomeState().SoundEffectsEnabled &&
                tray.IsChecked == host.GetHomeState().MinimizeToTray, "pending diagnostics never expose stale capabilities or inverted local preferences");
            Check(w.HandleShortcutKey(Key.Escape) && opener.IsFocused, "pending diagnostics can close without losing keyboard focus");
            Click(mute);
            Check(!host.GetHomeState().SoundEffectsEnabled && AutomationProperties.GetName(mute)!.Contains("Unmute sound effects"),
                "mute updates its accessible action before settings reopen");
            Open(second);
            second.SetResult(diag with { InstallRoot = "second", SoundEffectsEnabled = false, CanSyncAccount = false, DiscordRpcEnabled = false });
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(state.Text == "second" && discord.IsEnabled && !sync.IsEnabled && sound.IsChecked == false,
                "fresh diagnostics apply current policy");
            first.SetResult(diag with { InstallRoot = "first", CanSyncAccount = true, DiscordRpcEnabled = true });
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(state.Text == "second" && !sync.IsEnabled && sound.IsChecked == false && discord.IsChecked == false,
                "late diagnostics cannot restore older account or sync actions");
            w.HandleShortcutKey(Key.Escape);
            var failed = new TaskCompletionSource<ForgeDiagnosticsState>();
            Open(failed);
            Check(!copy.IsEnabled && string.IsNullOrEmpty(Field<Avalonia.Controls.TextBox>(w, "settingsReportBox").Text),
                "previous report is cleared while diagnostics reload");
            failed.SetException(new IOException("offline fixture"));
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(!sync.IsEnabled && !copy.IsEnabled && sound.IsEnabled && tray.IsEnabled &&
                  state.Text?.Contains("unavailable", StringComparison.OrdinalIgnoreCase) == true &&
                  w.HandleShortcutKey(Key.Escape) && opener.IsFocused,
                  "unavailable diagnostics leave mute, tray and keyboard dismissal usable");
        }
        finally { w.Close(); }
    }


    static async Task Highlights()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var w = new ForgeShellWindow(host);
        try
        {
            w.Show();
            var proxy = (OfflineHost)host;
            var hero = Field<Button>(w, "heroButton");
            void Click() => hero.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            Click();
            Click();
            Check(proxy.PrimaryActions == 1, "two clicks while launch pending issue a single preview request");
            proxy.ActionDone.SetResult();
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Click();
            Check(proxy.PrimaryActions == 2, "primary action is available again after completion");
            hero.Content = "STALE ACTION";
            Click();
            Check(proxy.PrimaryActions == 2, "stale primary button cannot invoke a different action");
            hero.Content = host.GetHomeState().PrimaryActionLabel;
            Task Open(string version) => (Task)typeof(ForgeShellWindow).GetMethod("OpenWhatsNewAsync",
                BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(w, [version])!;
            var old = Open("1.1.1");
            Check(!Field<Button>(w, "whatsNewOpenWebButton").IsEnabled && w.HandleShortcutKey(Key.Escape),
                "pending release highlights never link to stale notes");
            await Open("2.4.0");
            ((OfflineHost)host).Held.SetResult(WhatsNewFetcher.BuildFallback("1.1.1"));
            await old;
            Check(Field<TextBlock>(w, "whatsNewTitle").Text?.EndsWith("v2.4.0") == true &&
                Field<StackPanel>(w, "whatsNewBulletsPanel").Children.Count > 0 &&
                w.HandleShortcutKey(Key.Escape) && Field<Button>(w, "heroButton").IsEffectivelyEnabled,
                "latest offline release notes survive delayed old result and return to playable home");
            Check(WhatsNewFetcher.NormalizeTag("2.4.0", true) == "linux-v2.4.0" &&
                  WhatsNewFetcher.NormalizeTag("2.4.0", false) == "v2.4.0", "Linux release identity stays distinct");
        }
        finally { w.Close(); }
    }

    static async Task Render(string output)
    {
        foreach (var name in PreviewForgeHost.AllPresets)
        {
            var host = new PreviewForgeHost(name);
            var w = new ForgeShellWindow(host, host.InitialOverlay);
            try
            {
                w.Show();
                var standardHeight = w.Height;
                await w.RenderSnapshotAsync(output, name, [1, 1.5]);
                // 1920x1080 at 200% leaves 960x540 DIP before taskbar and frame.
                w.Height = 460;
                await w.RenderSnapshotAsync(output, name, [2]);
                foreach (var (scale, tag) in new[] { (1d,100), (1.5,150), (2d,200) })
                {
                    using var bitmap = new Avalonia.Media.Imaging.Bitmap(Path.Combine(output, $"{name}-{tag}pct.png"));
                    Check(bitmap.PixelSize.Width == Math.Ceiling(w.Bounds.Width * scale) &&
                          bitmap.PixelSize.Height == Math.Ceiling((scale == 2 ? 460 : standardHeight) * scale),
                          $"{name} {tag}% PNG dimensions {bitmap.PixelSize}");
                }
                if (name == "setup-step2-qr")
                {
                    var image = Field<Avalonia.Controls.Image>(w, "setupQrImage");
                    var viewport = image.GetVisualAncestors().OfType<ScrollViewer>().First();
                    var y = image.TranslatePoint(default, viewport)?.Y;
                    Check(y >= 0 && y + image.Bounds.Height <= viewport.Bounds.Height + 1 && image.Bounds.Height >= 96,
                        $"demo QR visible inside setup scroll region {y}+{image.Bounds.Height}/{viewport.Bounds.Height}");
                    await host.TriggerSetupPrimaryActionAsync();
                    await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
                    Check(image.Source == null && viewport.Offset.Y == 0, "next setup step clears QR and starts at top");
                }
                if (name is "home-clones" or "home-regular" or "home-empire")
                {
                    var hero = Field<Button>(w, "heroButton");
                    var region = hero.GetVisualAncestors().OfType<ScrollViewer>().First();
                    var y = hero.TranslatePoint(default, region)?.Y;
                    Check(y >= 0 && y + hero.Bounds.Height <= region.Bounds.Height + 1, $"{name} launch fully visible");
                }
                if (name == "whats-new")
                    Check(w.IsWhatsNewOpen && Field<Avalonia.Controls.Grid>(w, "whatsNewOverlay").IsKeyboardFocusWithin &&
                        w.HandleShortcutKey(Key.Escape) && !w.IsWhatsNewOpen, "preview release highlights keyboard dismissal");
                Check(w.Bounds.Height <= 461 && w.Bounds.Width <= 920, $"{name} fits 200% work area {w.Bounds.Size}");
            }
            finally { w.Close(); }
        }
    }
}
