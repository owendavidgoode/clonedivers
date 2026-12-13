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
                    await SettingsContextChanges();
                    await AccessibleSelections();
                    await KeyboardReentry(output);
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
        public int DiagnosticsReads, SupportSaves;
        public void Publish(ForgeHomeState next)
        {
            State = next;
            // The preview raises StateChanged synchronously and never writes preferences.
            preview.SetMinimizeToTray(next.MinimizeToTray);
        }
        public bool SimulateClose, AllowClose;
        public TaskCompletionSource ShutdownDone { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public TaskCompletionSource ActionDone { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public TaskCompletionSource<WhatsNewResult> Held { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        protected override object? Invoke(MethodInfo? method, object?[]? args)
        {
            if (method!.Name == nameof(IForgeUiHost.GetDiagnosticsAsync) && Diagnostics != null)
            {
                DiagnosticsReads++;
                return Diagnostics;
            }
            if (method.Name == nameof(IForgeUiHost.GetHomeState) && State != null) return State;
            if (method.Name == nameof(IForgeUiHost.SaveSupportReportAsync))
            {
                SupportSaves++;
                return Task.FromResult<string?>(null);
            }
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


    // Inspect the keyboard ring itself. A control can be focused while its
    // outline is incorrectly rendered at the origin of the window.
    static bool HasLightEdge(System.Drawing.Bitmap image, double scale, double x, double y, double width)
    {
        int first = (int)Math.Ceiling((x + 14) * scale);
        int end = (int)Math.Floor((x + width - 14) * scale);
        if (first < 0 || end > image.Width || first >= end) return false;
        for (int line = (int)Math.Floor((y + 1) * scale); line < (y + 7) * scale; line++)
        {
            if (line < 0 || line >= image.Height) continue;
            int light = 0;
            for (int i = first; i < end; i++)
            {
                var p = image.GetPixel(i, line);
                if (p.R > 210 && p.G > 210 && p.B > 210) light++;
            }
            if (light >= 0.8 * (end - first)) return true;
        }
        return false;
    }

    static async Task KeyboardReentry(string output)
    {
        static async Task Drain() => await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
        static void Click(Button b) => b.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
        static void Trace(ForgeShellWindow w, Avalonia.Controls.Control c, string label) =>
            Console.WriteLine($"FOCUS {label} active={w.IsActive} focused={c.IsFocused} visible={c.IsEffectivelyVisible} " +
                $"enabled={c.IsEffectivelyEnabled} scale={w.RenderScaling} bounds={c.Bounds} window={w.Bounds.Size}");

        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var diag = await host.GetDiagnosticsAsync();
        var held = new TaskCompletionSource<ForgeDiagnosticsState>();
        proxy.Diagnostics = held.Task;
        var settings = new ForgeShellWindow(host, "settings");
        try
        {
            settings.Show();
            await Drain();
            var close = Field<Button>(settings, "settingsCloseButton");
            var sound = Field<Avalonia.Controls.CheckBox>(settings, "settingsSfxCheck");
            var path = Field<TextBlock>(settings, "settingsInstallPath");
            var copy = Field<Button>(settings, "settingsCopyReportButton");
            // Ghost buttons animate their border for 150 ms.
            for (int i = 0; i < 30 && (!close.IsFocused || !Equals(close.BorderBrush, ForgeTheme.TextPrimary)); i++)
                await Task.Delay(25);
            Trace(settings, close, "initial-settings");
            Check(settings.IsSettingsOpen && !copy.IsEnabled && path.Text == "Loading diagnostics…" &&
                  sound.IsChecked == host.GetHomeState().SoundEffectsEnabled, "initial Settings loads before diagnostics complete");
            Check(close.IsFocused && Equals(close.BorderBrush, ForgeTheme.TextPrimary) && close.BorderThickness.Left > 0,
                "initial Settings close has a visible focus outline");
            sound.Focus(NavigationMethod.Tab);
            sound.IsChecked = false;
            Trace(settings, sound, "muted-while-loading");
            Check(sound.IsFocused && !host.GetHomeState().SoundEffectsEnabled, "mute can change during the initial request");
            held.SetResult(diag with { AccountSummary = "initial", SoundEffectsEnabled = true });
            await Drain();
            Check(path.Text == diag.InstallRoot && Field<TextBlock>(settings, "settingsAccountSummary").Text == "initial" &&
                  copy.IsEnabled && sound.IsChecked == false && sound.IsFocused,
                "completed diagnostics preserve current mute and focus");
            settings.HandleShortcutKey(Key.Escape);
            var opener = Field<Button>(settings, "settingsButton");
            opener.Focus(NavigationMethod.Tab);
            proxy.Diagnostics = Task.FromResult(diag with { AccountSummary = "reopened" });
            Click(opener);
            await Drain();
            Trace(settings, close, "reopened-settings");
            Check(path.Text == diag.InstallRoot && Field<TextBlock>(settings, "settingsAccountSummary").Text == "reopened" &&
                  sound.IsChecked == false && close.IsFocused &&
                  settings.HandleShortcutKey(Key.Escape) && opener.IsFocused, "settings reopen preserves mute and returns focus");
        }
        finally { settings.Close(); }

        var preview = new PreviewForgeHost("home-clones");
        var w = new ForgeShellWindow(preview) { Width = 760, Height = 420 };
        try
        {
            w.Show();
            await Drain();
            var open = Field<Button>(w, "customizeOpenButton");
            var drawer = Field<Avalonia.Controls.Grid>(w, "customizeOverlay");
            var low = Field<Dictionary<string, Border>>(w, "tierRows")[PerformanceTierAdvisor.Low512];
            var advanced = Field<Border>(w, "advancedHeaderBorder");
            var view = Field<ScrollViewer>(w, "drawerScrollViewer");
            void Open()
            {
                open.Focus(NavigationMethod.Tab);
                Click(open);
            }
            async Task Reset()
            {
                if (w.IsCustomizeOpen) w.HandleShortcutKey(Key.Escape);
                await preview.SetPerformanceTierAsync(PerformanceTierAdvisor.High);
                await Drain();
                Open();
                await Drain();
            }
            bool Unchanged() => preview.GetHomeState().PerformanceTier == PerformanceTierAdvisor.High;
            await Reset();
            var peer = (Avalonia.Automation.Provider.IInvokeProvider)
                Avalonia.Automation.Peers.ControlAutomationPeer.CreatePeerForElement(low)!;
            low.Focus(NavigationMethod.Tab);
            Check(low.IsFocused && drawer.IsKeyboardFocusWithin, "focused tier before posting automation");
            Trace(w, low, "queued-before-close");
            peer.Invoke();
            w.HandleShortcutKey(Key.Escape);
            await Drain();
            Trace(w, open, "returned-after-close");
            Check(!drawer.IsVisible && open.IsFocused && Unchanged(), "hidden tier callback cannot commit after Escape");
            await Reset();
            peer.Invoke();
            w.HandleShortcutKey(Key.Escape);
            Open();
            await Drain();
            Check(drawer.IsKeyboardFocusWithin && Unchanged(), "same tier control reopened before dispatch rejects old work");
            await Reset();
            peer.Invoke();
            drawer.IsEnabled = false;
            drawer.IsEnabled = true;
            await Drain();
            Check(Unchanged(), "suspended and resumed drawer rejects queued work");
            await Reset();
            peer.Invoke();
            await Drain();
            Check(preview.GetHomeState().PerformanceTier == PerformanceTierAdvisor.Low512, "fresh visible tier invocation works");
            advanced.BringIntoView();
            advanced.Focus(NavigationMethod.Tab);
            await Drain();
            Check(advanced.IsFocused, "Advanced has keyboard focus before activation");
            Trace(w, advanced, "advanced-before");
            foreach (var state in new[] { "Expanded", "Collapsed" })
            {
                advanced.RaiseEvent(new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyDownEvent, Key = Key.Enter });
                advanced.RaiseEvent(new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyUpEvent, Key = Key.Enter });
                await Drain();
                await w.RenderSnapshotAsync(Path.Combine(output, "focus"), state, [1, 1.5, 2]);
                Trace(w, advanced, state);
                var at = advanced.TranslatePoint(default, w);
                foreach (var (scale, tag) in new[] { (1d, 100), (1.5, 150), (2d, 200) })
                {
                    using var image = new System.Drawing.Bitmap(Path.Combine(output, "focus", $"{state}-{tag}pct.png"));
                    Check(at is { } posInWindow && HasLightEdge(image, scale, posInWindow.X, posInWindow.Y, advanced.Bounds.Width)
                        && !HasLightEdge(image, scale, 0, 0, 275), $"{state} {tag}% keyboard outline tracks the card at {at}");
                }
                var pos = advanced.TranslatePoint(default, view);
                Check(advanced.IsFocused && advanced.IsEffectivelyVisible && advanced.Bounds.Height > 0 && view.Bounds.Height > 0 &&
                      pos is { } p && p.Y >= -1 && p.Y + advanced.Bounds.Height <= view.Bounds.Height + 1,
                      $"keyboard focus stays within compact scroll region when {state} at {pos}");
                Check(Avalonia.Automation.Peers.ControlAutomationPeer.CreatePeerForElement(advanced)?.GetItemStatus() == state,
                    $"Advanced exposes {state} to assistive technology");
            }
            low.Focus(NavigationMethod.Tab);
            await Drain();
            Trace(w, low, "focus-left-advanced");
            await w.RenderSnapshotAsync(Path.Combine(output, "focus"), "Transferred", [1]);
            using (var image = new System.Drawing.Bitmap(Path.Combine(output, "focus", "Transferred-100pct.png")))
            {
                Check(low.IsFocused && low.TranslatePoint(default, w) is { } tierPoint &&
                      HasLightEdge(image, 1, tierPoint.X, tierPoint.Y, low.Bounds.Width),
                      "selected tier gains keyboard outline");
                Check(!advanced.IsFocused && advanced.TranslatePoint(default, w) is { } advancedPoint &&
                      advancedPoint.Y > 0 && advancedPoint.Y + 7 < image.Height &&
                      !HasLightEdge(image, 1, advancedPoint.X, advancedPoint.Y, advanced.Bounds.Width),
                      "Advanced loses keyboard outline when focus moves to the selected tier");
            }
            Check(w.HandleShortcutKey(Key.Escape) && open.IsFocused, "keyboard dismissal restores the compact drawer opener");
            await Reset();
            peer.Invoke();
            drawer.IsVisible = false;
            await Drain();
            Check(Unchanged(), "hidden ancestor alone blocks posted work");
            drawer.IsVisible = true;
            await Drain();
            peer.Invoke();
            await Drain();
            Check(preview.GetHomeState().PerformanceTier == PerformanceTierAdvisor.Low512,
                "same control works when visible and explicitly requested again");
        }
        finally { w.Close(); }
    }

    // Change the account while the same drawer remains open. No live profile,
    // manager, clipboard, disk analysis or current Windows account is consulted.
    static async Task SettingsContextChanges()
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflineHost>();
        var proxy = (OfflineHost)host;
        var baseline = host.GetHomeState() with
        {
            AccountImported = true, InstallRoot = @"D:\FixtureA", HasInstallation = true,
            IsSessionRunning = false, IsBusy = false, ControlsLocked = false
        };
        var initial = (await host.GetDiagnosticsAsync()) with
        {
            InstallRoot = baseline.InstallRoot,
            AccountSummary = "fixture account A", RawReportText = "private A",
            DiscordReportText = "share A", CanSyncAccount = true
        };
        proxy.State = baseline;
        proxy.Diagnostics = Task.FromResult(initial);
        var w = new ForgeShellWindow(host);
        static async Task Drain() => await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
        try
        {
            w.Show();
            await Drain();
            var opener = Field<Button>(w, "settingsButton");
            var summary = Field<TextBlock>(w, "settingsAccountSummary");
            var report = Field<Avalonia.Controls.TextBox>(w, "settingsReportBox");
            var sync = Field<Button>(w, "settingsSyncAccountButton");
            var copy = Field<Button>(w, "settingsCopyReportButton");
            var save = Field<Button>(w, "settingsSaveReportButton");
            var mute = Field<Avalonia.Controls.CheckBox>(w, "settingsSfxCheck");
            var tray = Field<Avalonia.Controls.CheckBox>(w, "settingsTrayCheck");
            bool Cleared() => string.IsNullOrEmpty(summary.Text) && string.IsNullOrEmpty(report.Text) &&
                string.IsNullOrEmpty(Field<string>(w, "latestDiscordReport")) &&
                !sync.IsEnabled && !copy.IsEnabled && !save.IsEnabled && mute.IsEnabled && tray.IsEnabled;

            opener.Focus(NavigationMethod.Tab);
            opener.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            await Drain();
            Check(w.IsSettingsOpen && summary.Text == initial.AccountSummary && report.Text == "share A" &&
                  copy.IsEnabled && save.IsEnabled && sync.IsEnabled, "verified mock diagnostics available before transition");
            var first = proxy.DiagnosticsReads;
            proxy.Publish(baseline with { SoundEffectsEnabled = !baseline.SoundEffectsEnabled });
            await Drain();
            Check(proxy.DiagnosticsReads == first && summary.Text == initial.AccountSummary,
                  "unrelated preference update does not restart disk analysis");

            var stale = new TaskCompletionSource<ForgeDiagnosticsState>();
            proxy.Diagnostics = stale.Task;
            proxy.Publish(baseline with { AccountImported = false });
            await Drain();
            Check(w.IsSettingsOpen && Cleared(), "losing account clears the displayed report, actions and cached copy immediately");
            var second = proxy.DiagnosticsReads;
            proxy.Publish(baseline with { AccountImported = false });
            await Drain();
            Check(proxy.DiagnosticsReads == second, "repeated identical state does not issue duplicate diagnostics");

            var pending = new TaskCompletionSource<ForgeDiagnosticsState>();
            var replacement = baseline with { InstallRoot = @"D:\FixtureB" };
            proxy.Diagnostics = pending.Task;
            proxy.Publish(replacement);
            await Drain();
            stale.SetResult(initial with { AccountSummary = "outdated account", DiscordReportText = "outdated report" });
            await Drain();
            Check(Cleared(), "late first-root response does not re-enable account controls");
            var current = initial with
            {
                InstallRoot = replacement.InstallRoot, AccountSummary = "fixture account B",
                DiscordReportText = "share B", CanSyncAccount = false
            };
            pending.SetResult(current);
            await Drain();
            Check(summary.Text == current.AccountSummary && report.Text == "share B" &&
                  !sync.IsEnabled && copy.IsEnabled, "latest root supplies the account and permissions");

            var next = new TaskCompletionSource<ForgeDiagnosticsState>();
            proxy.Diagnostics = next.Task;
            var newOwner = replacement with { DiagnosticsRevision = replacement.DiagnosticsRevision + 1 };
            proxy.Publish(newOwner);
            await Drain();
            Check(Cleared(), "same-root imported-to-imported replacement invalidates the previous account");
            next.SetResult(current with { AccountSummary = "fixture account C", DiscordReportText = "share C" });
            await Drain();
            Check(summary.Text == "fixture account C" && report.Text == "share C",
                  "same-root owner revision refreshes visible diagnostics");

            // A click can arrive before the UI queue drains the new state.
            var noShare = new TaskCompletionSource<ForgeDiagnosticsState>();
            proxy.Diagnostics = noShare.Task;
            var changed = newOwner with { DiagnosticsRevision = newOwner.DiagnosticsRevision + 1 };
            proxy.Publish(changed);
            save.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent));
            Check(proxy.SupportSaves == 0 && Cleared(), "the previous account's Save action cannot win a queued refresh");
            noShare.SetResult(current with { RawReportText = "local only", DiscordReportText = "" });
            await Drain();
            Check(!copy.IsEnabled && save.IsEnabled && string.IsNullOrEmpty(report.Text) &&
                  string.IsNullOrEmpty(Field<string>(w, "latestDiscordReport")),
                  "a missing shareable report never falls back to raw diagnostics");

            var duringSession = changed with { IsSessionRunning = true, ControlsLocked = true };
            proxy.Diagnostics = Task.FromResult(current with { CanSyncAccount = true, CanVerifyAndRepair = true, CanCleanCache = true });
            proxy.Publish(duringSession);
            await Drain();
            Check(!sync.IsEnabled && !Field<Button>(w, "settingsCleanCacheButton").IsEnabled &&
                  !Field<Button>(w, "settingsVerifyRepairButton").IsEnabled && !Field<Button>(w, "settingsLocateButton").IsEnabled,
                  "the current running state overrides idle capabilities in a returned report");
            proxy.Diagnostics = Task.FromResult(initial);
            proxy.Publish(changed);
            await Drain();
            Check(Cleared() && Field<TextBlock>(w, "settingsInstallPath").Text!.Contains("Installation changed"),
                  "a current request cannot publish a report for a different root");
            var running = new TaskCompletionSource<ForgeDiagnosticsState>();
            proxy.Diagnostics = running.Task;
            proxy.Publish(duringSession);
            await Drain();
            Check(!sync.IsEnabled && !Field<Button>(w, "settingsCleanCacheButton").IsEnabled &&
                  !Field<Button>(w, "settingsVerifyRepairButton").IsEnabled,
                  "in-session transition disables idle-only actions without waiting for analysis");
            Check(w.HandleShortcutKey(Key.Escape) && !w.IsSettingsOpen,
                  "dismissal still works during a context change");
            running.SetResult(initial);
            await Drain();
            Check(!w.IsSettingsOpen && summary.Text != initial.AccountSummary,
                  "closed settings ignore obsolete session results");
        }
        finally { w.Close(); }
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
            second.SetResult(diag with { InstallRoot = host.GetHomeState().InstallRoot, SoundEffectsEnabled = false, CanSyncAccount = false, DiscordRpcEnabled = false });
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(state.Text == host.GetHomeState().InstallRoot && discord.IsEnabled && !sync.IsEnabled && sound.IsChecked == false,
                "fresh diagnostics apply current policy");
            first.SetResult(diag with { InstallRoot = "first", CanSyncAccount = true, DiscordRpcEnabled = true });
            await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
            Check(state.Text == host.GetHomeState().InstallRoot && !sync.IsEnabled && sound.IsChecked == false && discord.IsChecked == false,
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

    static bool IsHomePreview(string name) =>
        name is "home-clones" or "home-regular" or "home-empire" or "home-update" or
                "home-stepdown" or "home-resume";

    static bool EntirelyInside(Avalonia.Controls.Control child, Avalonia.Controls.Control area) =>
        child.IsEffectivelyVisible && child.Bounds.Width > 0 && child.Bounds.Height > 0 &&
        child.TranslatePoint(default, area) is { } corner && corner.X >= -1 && corner.Y >= -1 &&
        corner.X + child.Bounds.Width <= area.Bounds.Width + 1 &&
        corner.Y + child.Bounds.Height <= area.Bounds.Height + 1;

    static void CheckHomeActions(ForgeShellWindow w, string name, string size)
    {
        var home = Field<Avalonia.Controls.Control>(w, "homeView");
        var secondary = Field<Button>(w, "secondaryButton");
        void CheckButton(Button button, string action)
        {
            var position = button.TranslatePoint(default, home);
            Check(EntirelyInside(button, home) && EntirelyInside(button, w) &&
                  button.GetVisualAncestors().OfType<ScrollViewer>().All(region => EntirelyInside(button, region)),
                  $"{name} {size} {action} fully visible {position} + {button.Bounds.Size} in {home.Bounds.Size}");
        }
        CheckButton(Field<Button>(w, "heroButton"), "primary action");
        if (secondary.IsVisible) CheckButton(secondary, "secondary action");
    }

    static async Task CheckHomeScrolling(ForgeShellWindow w, string name)
    {
        var deck = Field<Border>(w, "statusDeck");
        var viewport = deck.GetVisualAncestors().OfType<ScrollViewer>().First();
        var primary = Field<Button>(w, "heroButton");
        Check(EntirelyInside(deck, viewport) && EntirelyInside(deck, w),
              $"{name} compact status fully visible before scrolling");
        // Also force an overflow after rendering to check the scroll path.
        viewport.MaxHeight = deck.Bounds.Height + 12;
        w.UpdateLayout();
        var top = primary.TranslatePoint(default, w);
        viewport.ScrollToEnd();
        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Background);
        w.UpdateLayout();
        Check(viewport.Offset.Y > 0 && EntirelyInside(deck, viewport) && EntirelyInside(deck, w),
              $"{name} status deck is reachable at the end of the scroll area");
        Check(top is { } start && primary.TranslatePoint(default, w) is { } end &&
              Math.Abs(end.Y - start.Y) < 1 && Math.Abs(end.X - start.X) < 1,
              $"{name} scrolling status keeps actions in place");
        CheckHomeActions(w, name, "scrolled");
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
                if (IsHomePreview(name)) CheckHomeActions(w, name, "standard");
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
                if (IsHomePreview(name))
                {
                    CheckHomeActions(w, name, "compact");
                    await CheckHomeScrolling(w, name);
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
