# SinWarp

**Eight-voice bass synthesizer for standalone MPC Gen2** · ARM64 · VST2 instrument · MIT

A synthesizer designed for sine wave compression. Start with a pure sine wave and add up to 4 stages of saturation, compression, filtering and limiting to make evolving and interesting basses and sound designs. A popular sound design technique in drum and bass, dubstep and industrial genres- sine wave compression involves distorting, modulating and compressing a basic sign wave repeatedly to create interesting, unexpected and morphing sounds. Typically done with inserts- this synth conveniently puts all the tools for sine wave compression in one place.

![Main page with Sub Thru and four stage rows](assets/main.png)

## Try a patch

Load **Pure Sine** to start from scratch, or pick one of 55 bass patches. Try **Eight Bar Fog** for a slow sweep, **Cheek Talk** for rhythmic movement and **Motor Cortex** for a sharper growl.

1. Tap **Main** again for Performance. Each row controls one stage’s cutoff, resonance, LFO rate and depth.
2. Open **Modulation** to route four LFOs and two envelopes. Double-tap Destination to select a target. Use a negative depth to reverse the movement.
3. Tap a stage tab until **Processor Order** appears. Choose one of four starting orders or swap positions with the knobs. Main follows the new order.
4. Turn on **Sub Thru** and raise Sub Volume gradually. The clean sine follows note pitch and amp envelope and enters after Master Mix. Leave headroom when layering it.

![Processor Order with four shortcut buttons](assets/order.png)

## Compatibility and installation

Version 0.7.36 is a development build targeting MPC Key 37 Gen2. Hardware testing is in progress. The current build produces a Linux AArch64 plugin. Gen1 and desktop hosts are unsupported.

For a manually built package on an MPC configured for community plugins, back up your projects and presets. Extract the ZIP and copy the intact `SinWarp - VST - SinWarp` folder into `VST2 Plugins` on internal storage. Move any previous copy outside the plugin directory first. Restart the MPC and load SinWarp on a plugin track. To roll back, restore the previous folder and restart.

[Open MPC setup guide](https://open-mpc.github.io/) · [Controls and patch saving](Controls.md)

## Feedback

Please include the device model, MPC OS version, SinWarp version, patch, tempo and steps to reproduce in a GitHub issue. Hardware confirmation of controller routing, project recall and CPU use is especially helpful.

## Build on Windows

Use PowerShell 7, Zig 0.17.1, Python with Pillow, and the inMusic MPC SDK at the revision listed in THIRD_PARTY_NOTICES.md.

    .\Build.ps1 -Zig 'C:\path\to\zig.exe' -BuildDirectory 'C:\path\to\build' -Python 'C:\path\to\python.exe' -MpcSdk 'C:\path\to\MPCSDK'

The script builds the ARM64 plugin, runs desktop tests, generates skin data from the compiled parameter definitions, and validates the native package. It writes SinWarp-MPC-v0.7.36.zip and a desktop overview preview in the build directory.

## License

SinWarp is available under the [MIT License](LICENSE). The vendored SDK retains its [original license](vendor/LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md).
