using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Threading;

[Flags]
internal enum PadInput
{
    Up = 1, Down = 2, Left = 4, Right = 8,
    Confirm = 16, Back = 32, PreviousTab = 64, NextTab = 128,
}

internal sealed class MenuGamepad
{
    private const PadInput Directions = PadInput.Up | PadInput.Down | PadInput.Left | PadInput.Right;
    private readonly DispatcherTimer timer;
    private readonly Action<PadInput> onInput;
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private bool initialized;
    private bool unavailable;
    private bool ready;
    private PadInput previous;
    private long nextRepeat;

    internal MenuGamepad(Dispatcher dispatcher, Action<PadInput> onInput)
    {
        this.onInput = onInput;
        timer = new DispatcherTimer(DispatcherPriority.Input, dispatcher)
        {
            Interval = TimeSpan.FromMilliseconds(8),
        };
        timer.Tick += ReadInput;
    }

    internal void Start()
    {
        if (unavailable || timer.IsEnabled) return;
        try
        {
            if (!initialized) initialized = StartGamepads() != 0;
            if (initialized) timer.Start();
        }
        catch (DllNotFoundException) { unavailable = true; }
        catch (EntryPointNotFoundException) { unavailable = true; }
        catch (BadImageFormatException) { unavailable = true; }
    }

    internal void Pause()
    {
        timer.Stop();
        ready = false;
        previous = 0;
    }

    internal void Stop()
    {
        Pause();
        if (!initialized) return;
        StopGamepads();
        initialized = false;
    }

    private void ReadInput(object sender, EventArgs args)
    {
        var state = ReadGamepad();
        // Poll quickly during navigation, but avoid frequent device scans with no pad.
        var interval = TimeSpan.FromMilliseconds(state < 0 ? 250 : 8);
        if (timer.Interval != interval) timer.Interval = interval;
        // Wait for a neutral state after a connection or returning from the game.
        if (state < 0)
        {
            ready = false;
            previous = 0;
            return;
        }
        if (!ready)
        {
            ready = state == 0;
            return;
        }

        var current = (PadInput)state;
        var direction = current & Directions;
        var pressed = current & ~previous;
        var now = clock.ElapsedMilliseconds;
        if (direction != (previous & Directions)) nextRepeat = now + 350;
        else if (direction != 0 && now >= nextRepeat)
        {
            pressed |= direction;
            nextRepeat = now + 125;
        }
        previous = current;
        if (pressed != 0) onInput(pressed);
    }

    [DllImport("launcher-gamepad.dll", EntryPoint = "start_gamepads", CallingConvention = CallingConvention.Cdecl)]
    private static extern int StartGamepads();
    [DllImport("launcher-gamepad.dll", EntryPoint = "stop_gamepads", CallingConvention = CallingConvention.Cdecl)]
    private static extern void StopGamepads();
    [DllImport("launcher-gamepad.dll", EntryPoint = "read_gamepad", CallingConvention = CallingConvention.Cdecl)]
    private static extern int ReadGamepad();
}
