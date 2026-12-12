namespace Clonedivers;

/// <summary>Concurrent requests for the same installation and account share one sync attempt.
/// A second caller can stop waiting without cancelling the original owner's work. Completed
/// requests are never cached. A retry always obtains fresh state from the official verifier.</summary>
internal sealed class AccountSyncRequests
{
    readonly object gate = new();
    readonly Dictionary<string, TaskCompletionSource> pending = new(StringComparer.Ordinal);

    internal Task RunAsync(string scope, Func<CancellationToken, Task> start, CancellationToken ct)
    {
        if (ct.IsCancellationRequested) return Task.FromCanceled(ct);
        TaskCompletionSource completion;
        lock (gate)
        {
            if (pending.TryGetValue(scope, out var other))
                return other.Task.WaitAsync(ct);
            completion = new(TaskCreationOptions.RunContinuationsAsynchronously);
            pending.Add(scope, completion);
        }
        _ = ExecuteAsync(scope, start, ct, completion);
        return completion.Task;
    }

    async Task ExecuteAsync(string scope, Func<CancellationToken, Task> start, CancellationToken ct,
        TaskCompletionSource completion)
    {
        Exception? error = null;
        try { await start(ct).ConfigureAwait(false); }
        catch (Exception e) { error = e; }
        lock (gate)
        {
            pending.Remove(scope);
            if (error is OperationCanceledException cancellation) completion.TrySetCanceled(cancellation.CancellationToken);
            else if (error != null) completion.TrySetException(error);
            else completion.TrySetResult();
        }
    }
}