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
                    await Highlights();
                    await Render(output);
                    AccessibilityIntegrationTests.Keyboard(Check);
                    await Task.Run(async () =>
                    {
                        await AccessibilityIntegrationTests.Discord(Check);
                        TelemetryTests.Run(output, Check);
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
        public int PrimaryActions;
        public TaskCompletionSource ActionDone { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        public TaskCompletionSource<WhatsNewResult> Held { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);
        protected override object? Invoke(MethodInfo? method, object?[]? args)
        {
            if (method!.Name == nameof(IForgeUiHost.TriggerPrimaryActionAsync))
            {
                PrimaryActions++;
                return ActionDone.Task;
            }
            if (method.Name != nameof(IForgeUiHost.FetchWhatsNewAsync)) return method.Invoke(preview, args);
            return (string?)args![0] == "1.1.1" ? Held.Task :
                Task.FromException<WhatsNewResult>(new HttpRequestException("offline fixture"));
        }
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
                await w.RenderSnapshotAsync(output, name, [1, 1.5]);
                // 1920x1080 at 200% leaves 960x540 DIP before taskbar and frame.
                w.Height = 460;
                await w.RenderSnapshotAsync(output, name, [2]);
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
