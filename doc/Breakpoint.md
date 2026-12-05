# Breakpoint manual

[<img src="./Breakpoint.png" height="480" title="Breakpoint">](./Breakpoint.md)

Time-stretched buffer delay with adjustable playback speed of the delayed signal.

## Buffers

The input signal is continuously captured in a buffer, while a second buffer is played back as the
wet signal. At each delay interval, the buffers swap.

The wet output's playback speed is adjustable (without pitch shifting, by default).

Capture/playback buffers are visually represented by the bars in the center of the module.

## Parameters

### Delay

The interval between buffer swaps:
* When the clock input is unpatched, it is a time delay, up to 8 seconds
* When the clock input is patched, it counts clock pulses

### Mix knob

The balance of the dry and wet signal in the mixed output signal:
* 0% mix is 100% dry
* 100% mix is 100% wet
* 50% mix is half each

### Playback speed (pbx)

The playback speed of the wet output buffer, from 0.125x to 8x.

Counter-clockwise of 12'oclock reverses the output.

Controllable via the CV input and attenuverter.

### Feedback (fb)

How much of the wet output signal is recaptured in the recording buffer.

Controllable via the CV input and attenuverter.

### Mask

Off by default.

When toggled on, the dry signal is excluded from the mixed output while there is wet signal.

For example, with mask on, a delay of 4 seconds, a playback speed of 4x, and a mix of 40%, a delay cycle is:
* One second of the wet buffer output, at 40% volume, with *no* dry signal mixed in
* Three seconds of the dry signal at 60% volume

## Inputs

### In

The input signal.

### Clock

When patched, the delay knob counts pulses of this signal instead of being time based.

### Sync

A trigger to this input restarts the delay timer.

## Outputs

### Wet

Wet signal output.

### Mix

Mixed signal output, with the balance controlled by the mix knob.

## Context menu

### Pitch correction

On by default.

Toggle off to disable pitch correction from playback speed frequency shifting.

### Realtime varispeed

Off by default, meaning changes to playback speed only apply to the next delay cycle.

Toggle on for playback speed changes to apply immediately to the wet output.
