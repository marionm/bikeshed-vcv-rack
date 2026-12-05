# Breakpoint buffer handoffs and fades

Breakpoint captures mono audio continuously through one `Timestretcher` and writes the stretched audio into two alternating fixed-size buffers. A trigger starts playback of the chunk that was being rendered. The other slot becomes the next render destination and can briefly still hold the outgoing playback tail.

## Knob values

The knob tooltips and Rack's right-click value editor use the same scales. Delay is in seconds on the internal timer and snaps to whole pulses with Clock patched. Mix, Feedback, and both CV attenuverters use percentages. Playback Speed takes a signed multiplier, so entering `-1` selects 1× reverse. The two dots on either side of noon mark −1× and +1×.

Sync restarts the timer or clock count while capture continues. The next swap happens when the new cycle comes due.

## Buffer bars

The top and bottom bars track the two buffer slots. The capture bar fills from left to right toward the trigger. With Clock patched, its fill estimates the next trigger from the previous cycle length. On the trigger, the bars exchange roles. The playback bar drains from right to left as the read cursor consumes the chunk, so faster playback drains sooner and slower playback may leave some of the bar full at the next handoff.

Each row lights up in 12 whole segments with 0.5 mm gutters. The green segments use Entropy Pool's room-brightness curve and stay easier to see than the empty segments when Rack's room lights are dimmed.

## Pitch correction

Pitch Correction is a context-menu toggle. It defaults to on, is saved per module in the patch, and turns back on when the module is initialized. With correction on, stretching preserves the input pitch. With it off, a 2× render rises an octave and a ½× render drops an octave. Reverse uses the same pitch change as forward at the same speed magnitude.

Toggling correction affects newly rendered audio during the current capture. Samples already rendered retain their pitch, so the effect is heard as playback reaches the affected audio. Realtime varispeed can introduce additional pitch changes by changing the read rate during playback.

## Playback handoff

[`BufferPair::startPlayback()`](BufferPair.hpp) saves the outgoing playback cursor and starts the incoming chunk. If audio remains at the outgoing cursor, [`Breakpoint::readWet()`](../Breakpoint.cpp) crossfades the two chunks with equal-power gains and a smoothstep curve for the fade progress. The overlap uses the available tail up to 256 Rack samples (about 5.3 ms at 48 kHz). A contiguous forward join at the same speed can continue at full gain.

- **Fade-in.** An incoming chunk gets a 10 ms fade-in when there is no usable outgoing tail and playback cannot continue seamlessly.
- **Fade-out.** The module uses the previous trigger interval to estimate when the next trigger will arrive. If a finished chunk is expected to run out with room for a fade before then, it ramps down over the final 10 ms of playback.
- **Wet release.** When wet audio runs out abruptly, the module ramps the last wet voltage to zero over 256 samples. This fallback can also bridge a handoff with no usable outgoing tail.

## Audio around the buffer boundary

- **Reverse guard.** When two renders are contiguous, [`PlaybackBuffer`](PlaybackBuffer.hpp) saves up to 256 samples from the end of the previous render. During the outgoing reverse crossfade, the cursor can read those samples past the beginning of its chunk. The guard is used only for the fade.
- **Forward render tail.** Playback starts on the trigger. When the next capture is forward, Breakpoint waits one stretcher input-latency interval before switching the write destination. During that interval, delayed render output extends the chunk that just started playing. When the next capture is reverse, the write destination switches on the trigger so that chunk has its starting end available at the following trigger.
- **Input staging.** If the next write slot still holds an outgoing fade, new input queues in the stretcher's existing staging buffer. Regular rendering into the slot waits until the fade releases it.

Breakpoint does no oversampling. At ½×, a second of input produces roughly two seconds of stretched audio at the Rack sample rate, within the fixed buffer capacity. With triggers one second apart, the unplayed part can supply the outgoing tail. There is no dedicated sub-1× overcapture past the trigger for crossfading. With realtime varispeed enabled, fractional playback positions use linear interpolation between stored samples.

## Input and dry fades

Connecting or disconnecting the audio input applies 5 ms of smoothing before capture, so the cable transition is smoothed in the recorded chunk as well as the dry path. With Mask enabled, dry gain ramps over 5 ms as wet playback becomes active or idle. The Mix knob blends that dry signal with the wet signal. Wet has a separate output.

Rack bypass routes Audio directly to Mix and silences Wet. Capture and playback pause while bypassed.

## Feedback

Feedback returns the previous sample from the Wet output to capture, where it mixes with the incoming audio and goes through stretching again. At 0% (the default), there is one wet pass. At 50%, the loop gain halves the level on each pass. At 100%, the return has unity gain up to ±10 V. The Mix knob and dry mask have no effect on the return.

Feedback CV adds to the Feedback knob every sample, with the result clamped to 0–100%. At full clockwise on the CV attenuverter, +10 V adds 100 percentage points. Full counterclockwise inverts the CV, and noon disables modulation.
