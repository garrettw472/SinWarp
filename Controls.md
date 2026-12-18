# SinWarp controls

## Factory and user presets

SinWarp ships with Pure Sine and 55 bass patches across Deep 140, Wobbles, Neuro, Dirty Bass, Experimental and Rolling DnB.

New instances and factory patches play one octave below incoming MIDI. Pure Sine starts with the stages bypassed, all filters set to 24 dB/oct Notch, and all LFOs tempo-synced and assigned to the matching stage cutoff. Saved states from earlier releases retain their original settings.

Pure Sine and new instances start with all four LFO depths at 0%. The mod wheel starts assigned to Warp Amount at +100%. Select a Warp mode to hear the wheel change the sound.

To save your edits as a new patch, open SinWarp in Program Edit and tap the MPC's Save icon. Name the preset and save it to your chosen drive. Use the folder icon to reopen the saved `.xpl` in another project.

## Touchscreen

- Tap Main again to open Performance. The four rows pair each stage's cutoff and resonance with the corresponding LFO's rate and depth. Each row maps left to right to Q-Links 1â€“4 in its own bank. Rate follows the LFO's Tempo Sync setting, showing Hz or beat divisions.

- Main provides warp buttons, Warp Amount, Master Mix, Volume and four stage rows with bypass and quick controls. At 0%, Master Mix plays the clean sine voice mix. At 100%, it plays the warped and processed path.
- Each Stage tab has three pages. Compressor and Saturation share the first, Clipper and Filter share the second, and Processor Order is on the third. Turn a Position knob or double-tap it to select a slot from 1 to 4. The processor in that slot swaps places with the one you moved. The first Main page arranges the controls in each stage's saved signal-chain order.
- Double-tap a choice marked with a down arrow to open the MPC choice list. Compression on the Main opens the Custom, Light, Medium and Heavy list.
- Master Mix is the only mix knob on the custom skin. New patches default to compressor enabled inside each stage. Pure Sine still bypasses the stages. Older projects retain their saved compressor bypass, settings and per-stage mix values.
- In Main Screen Mode, the four Q-Link banks follow stages 1â€“4 from top to bottom. Knobs 1â€“4 follow the visible slots from left to right. Use the stage button on the touchscreen for On/Off. Other Screen Mode maps follow the native tabs. The plugin-side Fine, Normal and Wide sensitivity control is pending a verified knob-specific input path.

## Modulation

The ADSR graphs follow their four controls and support dragging the stages. LFO previews update with shape, polarity, depth and timing.

The Modulation tab cycles through Amp Envelope, LFO 1 and LFO 2, LFO 3 and LFO 4, and Modulation Envelopes. MIDI controller routing is on Amp Envelope. Tap an LED waveform button to change the LFO shape.

**Attack Shape** sits next to Attack and adjusts each envelope independently from âˆ’100% to +100%. Zero gives a straight line. Negative curves rise quickly then flatten toward the peak. Positive curves rise gently then steepen toward the peak. The ADSR graph shows the attack shape alongside the timing and sustain controls.

**OTT** is a three-band compressor mode. It reduces loud signals and lifts quieter detail independently in the lows, mids, and highs. The Threshold, Ratio, Attack, Release, Knee, and Makeup knobs shape the effect. Presets saved with the retired Limiter mode load as Peak at 20:1 to keep a similar downward response.

Double-tap Destination on the touchscreen to pick a continuous synth or stage parameter. Destination controls are touch-only on Modulation pages. Each source has one destination and signed Depth. Several sources can share a destination, where their offsets add before the result is clamped. Set Destination to Off or Depth to zero to disable the route. Continuous destinations cover oscillator warp and FM, voice ADSR, master output, and continuous stage controls.

LFOs offer four wave shapes and free-running or tempo-derived rates. With Tempo Sync on, Rate offers straight, dotted (D), and triplet (T) timing from one bar through 1/32. Saved patches retain their original division. Previously recorded normalized automation of the Rate division or synced Rate Q-Link may select a different value because the list now has 18 entries. The two global ADSRs retrigger on every note-on and release after the last held note. Discrete modes, bypass switches and modulation-source controls are excluded from the destination list.

On Amp Envelope under MIDI Controllers, assign Note Velocity and Mod Wheel (MIDI CC1) using Destination and signed Depth. The most recent note-on sets velocity for these shared destinations. The mod wheel applies globally and MIDI Reset All Controllers returns it to zero. Controller positions are live inputs. Assignments and depths are saved with the project.

Dirt was removed from the touchscreen. Existing v0.6.0 projects still apply any saved Dirt routes. Saved LFO 1 destination choices keep their meaning. Because its destination list is longer, any host automation of the discrete LFO 1 Destination selector needs rechecking.

