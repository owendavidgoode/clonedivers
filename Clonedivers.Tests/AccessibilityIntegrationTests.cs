using System.Buffers.Binary;
using System.Reflection;
using System.Text;
using System.Text.Json;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Input;
using Clonedivers.Ui;

namespace Clonedivers.Tests;

internal static class AccessibilityIntegrationTests
{
    internal static void ActionCardKeyboard(Action<bool, string> check)
    {
        var type = typeof(ForgeShellWindow).GetNestedType("ActionCardBorder", BindingFlags.NonPublic)!;
        int invoked = 0;
        var card = (Avalonia.Controls.Control)Activator.CreateInstance(type,
            BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null,
            new object[] { (Func<Task>)(() => { invoked++; return Task.CompletedTask; }) }, null)!;
        check(card.Focusable, "performance/Advanced action cards participate in keyboard focus navigation");
        check(card.FocusAdorner == null, "action cards suppress the detached overlay and draw focus on the control");
        void Press(Avalonia.Input.Key key, KeyModifiers modifiers = KeyModifiers.None) => card.RaiseEvent(
            new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyDownEvent, Key = key, KeyModifiers = modifiers });
        void Release(Avalonia.Input.Key key) => card.RaiseEvent(
            new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyUpEvent, Key = key });
        Press(Avalonia.Input.Key.Enter); Release(Avalonia.Input.Key.Enter);
        Press(Avalonia.Input.Key.Space); Release(Avalonia.Input.Key.Space);
        check(invoked == 2, "Enter and Space activate an action card without pointer input");
        var beforeEnter = invoked;
        Press(Key.Enter); Press(Key.Enter); Press(Key.Enter);
        check(invoked == beforeEnter + 1, "three Enter keydowns before release invoke the card once");
        Release(Key.Enter);
        var beforeTap = invoked;
        Press(Key.Enter); Release(Key.Enter);
        check(invoked == beforeTap + 1, "a separate Enter press activates the same card again");
        var beforeBlur = invoked;
        Press(Key.Enter);
        card.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(InputElement.LostFocusEvent));
        Press(Key.Enter); Release(Key.Enter);
        check(invoked == beforeBlur + 2, "lost focus clears an Enter press released elsewhere");
        var beforeHide = invoked;
        Press(Key.Enter);
        card.IsVisible = false;
        card.IsVisible = true;
        Press(Key.Enter); Release(Key.Enter);
        check(invoked == beforeHide + 2, "reopening a card clears an Enter press released while hidden");
        var beforeHold = invoked;
        Press(Avalonia.Input.Key.Space); Press(Avalonia.Input.Key.Space); Press(Avalonia.Input.Key.Space);
        check(invoked == beforeHold, "holding Space does not repeatedly activate an action card");
        Release(Avalonia.Input.Key.Space);
        check(invoked == beforeHold + 1, "Space release activates an action card exactly once");
        var beforeLostFocus = invoked;
        Press(Avalonia.Input.Key.Space);
        card.RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(InputElement.LostFocusEvent));
        Release(Avalonia.Input.Key.Space);
        check(invoked == beforeLostFocus, "Space activation is cancelled when the card loses focus");
        var beforeBlockedInput = invoked;
        Press(Avalonia.Input.Key.Enter, KeyModifiers.Control);
        card.IsEnabled = false; Press(Avalonia.Input.Key.Space);
        check(invoked == beforeBlockedInput, "modified keys and disabled action cards do not activate");
        card.IsEnabled = true;
        var disabledParent = new Avalonia.Controls.StackPanel();
        disabledParent.Children.Add(card);
        disabledParent.IsEnabled = false;
        var peer = (Avalonia.Automation.Provider.IInvokeProvider)type.GetMethod("OnCreateAutomationPeer", BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(card, null)!;
        peer.Invoke();
        Avalonia.Threading.Dispatcher.UIThread.RunJobs();
        check(invoked == beforeBlockedInput, "automation cannot activate a card inside a disabled parent");
        var beforeQueuedInput = invoked;
        disabledParent.IsEnabled = true;
        peer.Invoke();
        disabledParent.IsEnabled = false;
        Avalonia.Threading.Dispatcher.UIThread.RunJobs();
        check(invoked == beforeQueuedInput, "queued automation respects a parent disabled before dispatch");
    }

    internal static void Keyboard(Action<bool, string> check)
    {
        if (Avalonia.Application.Current == null)
            AppBuilder.Configure<ForgeAvaloniaApp>().UsePlatformDetect().SetupWithoutStarting();
        ActionCardKeyboard(check);
        TierPointer(check);
        PreferenceFeedback(check);

        var host = new PreviewForgeHost("setup-step1");
        var shell = new ForgeShellWindow(host, host.InitialOverlay);
        try
        {
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(shell, [host.GetSetupState()]);
            var list = (Avalonia.Controls.Panel)typeof(ForgeShellWindow).GetField("setupDrivesList", BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(shell)!;
            var drive = host.GetSetupState().Drives.Select((d, i) => (d, i))
                .First(x => x.d.Root != host.GetSetupState().SelectedDriveRoot);
            var first = list.Children[drive.i];
            check(list.Children.All(c => c.Focusable && !string.IsNullOrWhiteSpace(AutomationProperties.GetName(c))),
                "setup drive choices are keyboard-focusable and expose accessible labels");
            first.RaiseEvent(new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyDownEvent, Key = Avalonia.Input.Key.Enter });
            first.RaiseEvent(new Avalonia.Input.KeyEventArgs { RoutedEvent = InputElement.KeyUpEvent, Key = Avalonia.Input.Key.Enter });
            check(host.GetSetupState().SelectedDriveRoot == drive.d.Root,
                "setup drive can be selected with Enter in an unshown preview");
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(shell, [host.GetSetupState()]);
            check(ReferenceEquals(first, list.Children[drive.i]),
                "setup selection refresh preserves the keyboard target control rather than detaching it");
            var beforeReorder = list.Children.ToArray();
            var reordered = host.GetSetupState() with { Drives = host.GetSetupState().Drives.Reverse().ToArray(), IsBusy = true };
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(shell, [reordered]);
            check(list.Children.SequenceEqual(beforeReorder.Reverse()) && list.Children.All(c => !c.IsEnabled),
                "drive reorder keeps existing controls and busy refresh disables activation");
            typeof(ForgeShellWindow).GetMethod("RefreshSetup", BindingFlags.NonPublic | BindingFlags.Instance)!.Invoke(shell,
                [reordered with { Drives = reordered.Drives.Skip(1).ToArray(), IsBusy = false }]);
            check(list.Children.Count == beforeReorder.Length - 1 && !list.Children.Contains(beforeReorder[^1]) && list.Children.All(c => c.IsEnabled),
                "removed drives disappear while retained controls re-enable after setup work");
        }
        finally { shell.Close(); }
    }

    static void TierPointer(Action<bool, string> check)
    {
        var host = new PreviewForgeHost("home-clones");
        var shell = new ForgeShellWindow(host);
        bool wasEnabled = UiSoundEffects.Enabled;
        UiSoundEffects.Enabled = false;
        try
        {
            const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
            typeof(ForgeShellWindow).GetField("showingCustomize", flags)!.SetValue(shell, true);
            typeof(ForgeShellWindow).GetMethod("RefreshAll", flags)!.Invoke(shell, null);
            var rows = (Dictionary<string, Border>)typeof(ForgeShellWindow).GetField("tierRows", flags)!.GetValue(shell)!;
            var row = rows[PerformanceTierAdvisor.Low512];
            row.Measure(new Avalonia.Size(360, 80));
            row.Arrange(new Rect(0, 0, 360, 80));
            var mouse = new Avalonia.Input.Pointer(1, PointerType.Mouse, true);
            var touch = new Avalonia.Input.Pointer(2, PointerType.Touch, true);
            var start = new Avalonia.Point(15, 15);
            void Down(IPointer pointer, bool right = false) => row.RaiseEvent(new PointerPressedEventArgs(
                row, pointer, row, start, 1, new PointerPointProperties(
                    right ? RawInputModifiers.RightMouseButton : RawInputModifiers.LeftMouseButton,
                    right ? PointerUpdateKind.RightButtonPressed : PointerUpdateKind.LeftButtonPressed),
                KeyModifiers.None, 1));
            void Up(IPointer pointer, bool right = false) => row.RaiseEvent(new PointerReleasedEventArgs(
                row, pointer, row, start, 3, new PointerPointProperties(RawInputModifiers.None,
                    right ? PointerUpdateKind.RightButtonReleased : PointerUpdateKind.LeftButtonReleased),
                KeyModifiers.None, right ? MouseButton.Right : MouseButton.Left));

            Down(mouse, right: true);
            Up(mouse, right: true);
            check(host.GetHomeState().AutoPerformanceTier, "secondary click keeps the automatic tier");
            host.SetPerformanceTierAsync(PerformanceTierAdvisor.Auto).GetAwaiter().GetResult();
            Down(touch);
            row.RaiseEvent(new PointerEventArgs(InputElement.PointerMovedEvent, row, touch, row,
                new Avalonia.Point(15, 45), 2, new PointerPointProperties(RawInputModifiers.LeftMouseButton,
                    PointerUpdateKind.Other), KeyModifiers.None));
            Up(touch);
            check(host.GetHomeState().AutoPerformanceTier, "a scroll that returns to its origin does not select a tier");
            host.SetPerformanceTierAsync(PerformanceTierAdvisor.Auto).GetAwaiter().GetResult();
            Down(mouse);
            row.IsEnabled = false;
            row.IsEnabled = true;
            Up(mouse);
            check(host.GetHomeState().AutoPerformanceTier, "disabling a tier cancels the pending click");
            host.SetPerformanceTierAsync(PerformanceTierAdvisor.Auto).GetAwaiter().GetResult();
            Down(mouse);
            check(host.GetHomeState().AutoPerformanceTier, "press alone does not change Auto");
            Up(mouse);
            check(!host.GetHomeState().AutoPerformanceTier &&
                host.GetHomeState().PerformanceTier == PerformanceTierAdvisor.Low512,
                "one primary click selects the released performance tier");
        }
        finally { UiSoundEffects.Enabled = wasEnabled; shell.Close(); }
    }

    public class OfflinePreferenceHost : LauncherUiFixture.OfflineHost, IForgePreferenceFeedback
    {
        public event Action? PreferenceSaveFailed;
        public bool RejectWrite;
        protected override object? Invoke(MethodInfo? method, object?[]? args)
        {
            var result = base.Invoke(method, args);
            if (method?.Name is nameof(IForgeUiHost.ToggleSoundEffects) or nameof(IForgeUiHost.SetDiscordRpcEnabled)
                or nameof(IForgeUiHost.SetMinimizeToTray))
                IForgePreferenceFeedback.Save(() =>
                {
                    if (RejectWrite) throw new IOException("private-test-path");
                }, PreferenceSaveFailed);
            return result;
        }
    }

    static void PreferenceFeedback(Action<bool, string> check)
    {
        var host = DispatchProxy.Create<IForgeUiHost, OfflinePreferenceHost>();
        var shell = new ForgeShellWindow(host);
        const BindingFlags flags = BindingFlags.NonPublic | BindingFlags.Instance;
        T Field<T>(string name) => (T)typeof(ForgeShellWindow).GetField(name, flags)!.GetValue(shell)!;
        bool wasEnabled = UiSoundEffects.Enabled;
        UiSoundEffects.Enabled = false;
        try
        {
            void Mute() => Field<Avalonia.Controls.Button>("muteButton").RaiseEvent(
                new Avalonia.Interactivity.RoutedEventArgs(Avalonia.Controls.Button.ClickEvent));
            Mute();
            check(!host.GetHomeState().SoundEffectsEnabled && !shell.IsErrorToastVisible,
                "successful header mute does not warn");
            ((OfflinePreferenceHost)host).RejectWrite = true;
            Mute();
            check(host.GetHomeState().SoundEffectsEnabled && shell.IsErrorToastVisible &&
                shell.ErrorToastMessage.Contains("next launch") && !shell.ErrorToastMessage.Contains("private-test-path"),
                "header save failure preserves the current choice and warns without private details");
            ((Task)typeof(ForgeShellWindow).GetMethod("OpenSettingsAsync", flags)!.Invoke(shell, null)!).GetAwaiter().GetResult();
            foreach (var name in new[] { "settingsSfxCheck", "settingsTrayCheck", "settingsDiscordCheck" })
            {
                Field<Border>("unhandledErrorBanner").IsVisible = false;
                var box = Field<Avalonia.Controls.CheckBox>(name);
                box.IsChecked = box.IsChecked != true;
                check(shell.IsSettingsOpen && shell.IsErrorToastVisible && !shell.ErrorToastMessage.Contains("private-test-path"),
                    $"Settings shows a safe persistence warning for {name}");
            }
            check(!host.GetHomeState().SoundEffectsEnabled, "failed Settings mute save keeps sound off this session");
        }
        finally { UiSoundEffects.Enabled = wasEnabled; shell.Close(); }
    }

    internal static async Task Discord(Action<bool, string> check)
    {
        // No pipe has connected. Neither close path should wait for the
        // connector or leave it probing the remaining local endpoints.
        foreach (bool asyncClose in new[] { false, true })
        {
            var pending = new TaskCompletionSource<Stream?>(TaskCreationOptions.RunContinuationsAsynchronously);
            CancellationToken connecting = default;
            using var rpc = new DiscordRpcClient("123456789012345678", ct =>
            {
                connecting = ct;
                return pending.Task.WaitAsync(ct);
            });
            var send = rpc.SetPresenceAsync("fixture", "offline");
            var queued = rpc.ClearPresenceAsync();
            if (!asyncClose) rpc.Dispose();
            var close = rpc.DisposeAsync();
            bool finished = close.IsCompletedSuccessfully;
            bool canceled = connecting.IsCancellationRequested;
            pending.TrySetResult(null);
            await close;
            bool sent = await send;
            bool cleared = await queued;
            check(finished && canceled && !sent && !cleared && !rpc.IsConnected,
                $"Discord cancels an absent connector and retires without a clear wait (async={asyncClose})");
        }
        using (var wire = new FakeIpc("valid"))
        using (var rpc = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(wire)))
        {
            bool sent = await rpc.SetPresenceAsync("fixture", "offline");
            await rpc.DisposeAsync();
            check(sent && wire.Writes == 3 && wire.Disposals == 1 && !rpc.IsConnected,
                "Discord still clears established presence before asynchronous disposal");
        }

        // A desktop IPC connection can finish after disposal. Do not start a
        // handshake on that late stream or leave a queued update waiting forever.
        foreach (var disposing in new[] { true, false })
        {
            using var wire = new FakeIpc("valid");
            var pending = new TaskCompletionSource<Stream?>(TaskCreationOptions.RunContinuationsAsynchronously);
            using var cancel = new CancellationTokenSource();
            using var rpc = new DiscordRpcClient("123456789012345678", _ => pending.Task);
            var send = rpc.SetPresenceAsync("fixture", "offline", ct: disposing ? default : cancel.Token);
            var queued = disposing ? rpc.ClearPresenceAsync(cancel.Token) : Task.FromResult(false);
            if (disposing) rpc.Dispose();
            cancel.Cancel();
            pending.SetResult(wire);
            var result = await send.WaitAsync(TimeSpan.FromSeconds(3));
            check(!result && !rpc.IsConnected && wire.Writes == 0 && wire.Disposals == 1,
                $"Discord retires a late connection exactly once before any write (dispose={disposing})");
            var settled = await Task.WhenAny(queued, Task.Delay(TimeSpan.FromSeconds(1)));
            check(settled == queued && !await queued, $"Discord drains canceled presence changes (dispose={disposing})");
        }
        foreach (var scenario in new[] { "bad-handshake", "error-handshake", "error-set", "malformed-set", "wrong-nonce", "ping-only" })
        {
            using var wire = new FakeIpc(scenario);
            using var rpc = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(wire));
            check(!await rpc.SetPresenceAsync("fixture", "offline") && !rpc.IsConnected,
                "Discord refuses unacknowledged activity: " + scenario);
        }
        using (var wire = new FakeIpc("ping-valid"))
        using (var rpc = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(wire)))
            check(await rpc.SetPresenceAsync("fixture", "offline") && wire.Pongs == 1,
                "Discord answers Ping and waits for its matching activity acknowledgement");
        using (var wire = new FakeIpc("error-clear"))
        using (var rpc = new DiscordRpcClient("123456789012345678", _ => Task.FromResult<Stream?>(wire)))
        {
            check(await rpc.SetPresenceAsync("fixture", "offline"), "Discord accepts a valid matching activity response");
            check(!await rpc.ClearPresenceAsync() && !rpc.IsConnected, "Discord does not report a rejected clear as successful");
        }
    }

    sealed class FakeIpc(string scenario) : Stream
    {
        readonly Queue<byte> incoming = new();
        int commands;
        internal int Pongs, Disposals, Writes;
        protected override void Dispose(bool disposing)
        {
            if (disposing) Disposals++;
            base.Dispose(disposing);
        }
        void Reply(int opcode, string json)
        {
            var bytes = Encoding.UTF8.GetBytes(json); var header = new byte[8];
            BinaryPrimitives.WriteInt32LittleEndian(header, opcode);
            BinaryPrimitives.WriteInt32LittleEndian(header.AsSpan(4), bytes.Length);
            foreach (var b in header.Concat(bytes)) incoming.Enqueue(b);
        }
        public override ValueTask WriteAsync(ReadOnlyMemory<byte> buffer, CancellationToken ct = default)
        {
            Writes++;
            var opcode = BinaryPrimitives.ReadInt32LittleEndian(buffer.Span);
            if (opcode == DiscordRpcClient.OpcodePong) { Pongs++; return ValueTask.CompletedTask; }
            if (opcode == DiscordRpcClient.OpcodeHandshake)
                Reply(1, scenario switch { "bad-handshake" => "{}", "error-handshake" => "{\"evt\":\"ERROR\"}",
                    _ => "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}" });
            else
            {
                commands++;
                using var request = JsonDocument.Parse(buffer[8..]);
                var nonce = request.RootElement.GetProperty("nonce").GetString();
                if (scenario is "ping-only" or "ping-valid") Reply(3, "{}");
                if (scenario == "ping-only") return ValueTask.CompletedTask;
                Reply(1, scenario == "malformed-set" ? "{invalid" : JsonSerializer.Serialize(new {
                    cmd = "SET_ACTIVITY", evt = scenario == "error-set" || scenario == "error-clear" && commands == 2 ? "ERROR" : null,
                    nonce = scenario == "wrong-nonce" ? "other-request" : nonce, data = new { } }));
            }
            return ValueTask.CompletedTask;
        }
        public override ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken ct = default)
        {
            int read = Math.Min(buffer.Length, incoming.Count);
            for (int i = 0; i < read; i++) buffer.Span[i] = incoming.Dequeue();
            return ValueTask.FromResult(read);
        }
        public override bool CanRead => true;
        public override bool CanSeek => false;
        public override bool CanWrite => true;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() { }
        public override int Read(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
    }
}
