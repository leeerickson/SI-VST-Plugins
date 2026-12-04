# StreamingIdiot Plugins

Thirteen audio effect plugins (VST3, VST2 and CLAP), built with [DPF](https://github.com/DISTRHO/DPF).

## Install (Windows)

1. Go to **[Releases → latest](https://github.com/leeerickson/SI-VST-Plugins/releases/latest)** and download `StreamingIdiot-Plugins-Setup-….exe`.
2. Run it. Leave everything ticked, or untick plugins and formats you don't want. If Windows says "Windows protected your PC", click **More info → Run anyway** (the installer isn't code-signed yet).
3. Rescan plugins in your host:
   - **Adobe Audition:** Effects → Audio Plug-In Manager → Scan for Plug-Ins. They appear under Effects → VST3 → StreamingIdiot.
   - **OBS Studio:** right-click an audio source → Filters → + → VST 2.x Plug-in, and pick an "SI …" plugin. Restart OBS if it was open during the install.

| Format | Installed to | For |
|---|---|---|
| VST3 | `C:\Program Files\Common Files\VST3\StreamingIdiot` | Audition, Premiere, most DAWs |
| VST2 | `C:\Program Files\VSTPlugins\SI ….dll` | OBS Studio, older hosts |
| CLAP | `C:\Program Files\Common Files\CLAP\StreamingIdiot` | Bitwig, REAPER |

Uninstall from Settings → Apps → StreamingIdiot Plugins. Prefer to copy files by hand? The release also has a `.zip` with `VST3`, `VST2` and `CLAP` folders; copy them to the places above.

### In every plugin
- **Smooth controls:** knob moves and automation glide over about 25 ms, so sweeping a filter or gain never zips or clicks.
- **Click-free bypass:** the host's bypass button fades over 20 ms and stays in time with the plugin's latency, so bypassing never causes a comb-filter blip.
- **Mono tracks:** the stereo plugins load on mono tracks as well as stereo (VST3).
- **Latency reported to the host** where a plugin needs it (Voice Studio, Upmixer, and SI Flanger in Through-zero mode), so tracks stay lined up.

## Audio Fixer

An all-in-one fixer for a mix or a master. The **Simple** view has six controls:

| Control | What it does |
|---|---|
| Weight | Deepens and fills out your bass: an octave below plus bass harmonics you can hear even on small speakers |
| Air | Adds sparkle and air: an octave above, a harmonic exciter and a gentle lift above about 6 kHz |
| Glue | Evens out loud and quiet parts (scales every band's compression; 0% turns it off) |
| Tone | Tilts the balance darker or brighter |
| Width | Spreads the stereo image. Bass is never widened. |
| Volume | Final level. Peaks are held under the ceiling. |
| Clean | Removes rumble (low cut), electrical hum (60 or 50 Hz plus harmonics) and room noise between phrases (a gentle gate) |
| Smooth | Softens harsh S sounds (de-esser) |
| Level | Rides your volume toward a loudness target, with a picker for -14 / -16 / -18 / -23 LUFS and a live loudness readout |

The Live tools (Clean, Smooth, Level) add no delay and do nothing at 0%. In the Detailed view you can set the low-cut frequency, hum (Off / 50 Hz / 60 Hz), where the gate opens and how fast it closes, where S sounds sit, and how quickly Level rides.

The shapes in the middle are your four bands, live. A shape's width is its stereo width and its height is its level, and a lid pressing down on it means that band is being compressed. Switch to **Detailed** to set everything per band.

Signal flow: **Input → Sub Octave + Air Octave (added to the signal) → 4-band split → per-band compressor + stereo width → Output → Limiter**

| Section | Controls | What it does |
|---|---|---|
| Harmonic repair | Sub Octave, Sub Source | Takes the bass below *Sub Source* and generates a copy **one octave lower** (flip-flop sub-harmonic divider, like a dbx 120 / octave pedal), then mixes it in. Adds low-end weight to thin recordings. |
| | Air Octave, Air Source | Takes the highs above *Air Source* and generates a copy **one octave higher** (analytic-signal frequency doubling), then mixes it in. Restores sparkle to dull or MP3-like audio. Content above the Nyquist limit is filtered out so it can't alias. |
| Crossovers | 3 crossover frequencies | Splits into Low / Low-Mid / High-Mid / High with 4th-order Linkwitz-Riley filters. When nothing is compressing, the bands sum back to perfectly flat. |
| Each band | Threshold, Ratio, Attack, Release | Compressor (soft knee, stereo-linked peak detection). The meter shows gain reduction. |
| | Gain / EQ | Make-up gain, which also works as a broad 4-band EQ. |
| | Width | Mid/side stereo width for that band: 0% = mono, 100% = unchanged, 200% = extra wide. Keep the Low band under 100% so the bass stays mono and punchy. |
| Output | Output, Ceiling, Limiter | Output gain, then a peak limiter that never lets the output go past the Ceiling. |

**Starting point:** set Sub Octave to 20–35% and Air Octave to 15–30%, then lower each band's Threshold until its meter shows 2–4 dB of gain reduction. Balance the bands with Gain / EQ and set the Ceiling to -1 dB.

**Presets** (pulldown in the header): Podcast Master, Livestream Mix, YouTube Loud, Live Voice, Gentle Music Master, Bass Boost, Bright and Airy, Broadcast -23, Lo-fi Warm and Start Fresh. Presets leave your Input and Volume alone.

## Room EQ

Flattens your speakers and room with pink noise and a measurement mic. Put it **last on the master bus**. The Simple view walks you through three steps (connect your mic, set the volume, measure) and then shows an analyzer screen: where your room is too loud (orange) or too quiet (purple), the correction (blue), the predicted result after correction (green), and the target you picked (dashed). Detailed view has the measurement settings and all 32 band sliders.

1. Put a measurement mic (an omni like the Behringer ECM8000 or Dayton EMM-6, or a USB measurement mic) at your listening position, at ear height, pointing at the ceiling.
2. In step 1, click the mic box and **pick your USB measurement mic** (for example the Dayton UMM-6). Room EQ opens it directly, so no routing is needed. (Or pick *DAW sidechain input* and route a mic track to the plugin's sidechain: in Reaper, use track routing to channels 3/4. In Cubase, Studio One, Ableton or FL Studio, use the plugin's sidechain selector. Don't monitor the mic track through the speakers.) The choice is saved with your project.
3. In step 2, pick the **speakers** Room EQ should play the test noise through (usually your audio interface's main outputs). With a mic chosen in the plugin, Room EQ plays the noise and measures by itself, so the DAW doesn't need to be playing. In DAW sidechain mode the picker is greyed out and reads *Your DAW's output*: the noise plays through whatever output your DAW uses.
   **Turn your monitor volume down first.** Click **TEST NOISE** and raise the speakers to a comfortable, moderately loud level (around 75–80 dB SPL). The MIC meter should sit in the green.
4. Click **Measure my room** and keep the room quiet. The plugin plays pink noise for *Measure Time* seconds and compares what the mic hears with the noise it sent out, in 32 bands. It then sets the 32 EQ sliders.
5. **Add more spots.** Move the mic about 30 cm (a foot) left, right, forward or back from your listening position and click **+ Add a spot**. Do this 2–4 times. Room EQ averages up to 5 spots, so the correction fixes what's true across your listening area instead of a dip that only exists at one exact point. **Start over** throws the spots away and measures fresh.
6. **Pick a target.** *Flat* aims for a perfectly even response. *Natural* (a good default) keeps a little extra bass and lets the top end slope down gently, which is how most people prefer speakers that measure flat to sound in a real room. *Warm* does more of both. Changing the target refits the correction straight away, no new measurement needed.
7. Fine-tune by hand if you like. **Strength** scales the whole correction, and **Correction on** toggles it so you can compare.

The measurements are saved with your project, so the chart is still there when you reopen it, and you can still change the target later.

**Mic calibration:** measurement mics come with a calibration file that describes the mic's own small errors. For a Dayton Audio UMM-6, download yours from daytonaudio.com using the serial number on the mic. In Room EQ, click **Add mic file** in step 1 (or **Load mic file** in Detailed), then pick the file. Step 1 will show "Calibrated", and every measurement after that subtracts the mic's error. The file is saved with your project. It reads Dayton Audio, miniDSP UMIK, REW `.cal`/`.txt`, `.frd` and CSV files, including files with decimal commas. If the highs come out too bright or too dull after measuring, click **Flip sign** in Detailed: some makers publish the correction instead of the mic's own response.

**Use the correction for all of Windows (Equalizer APO):** Room EQ only corrects audio that passes through your DAW. To correct everything your PC plays (YouTube, Spotify, games, calls), export the correction to [Equalizer APO](https://sourceforge.net/projects/equalizerapo/), a free tool that applies an EQ to all Windows audio before it reaches the sound card.

1. Install Equalizer APO. During setup, tick the output device your speakers are on, then restart Windows.
2. Measure your room in Room EQ as above.
3. Click **Use in all of Windows** and save the file. The save window opens in Equalizer APO's config folder (`C:\Program Files\EqualizerAPO\config`). Keep the name `StreamingIdiot-RoomEQ.txt`. If Windows won't let you save there, save to Documents and copy the file into that folder.
4. Open Equalizer APO's **Configuration Editor**, click the **+** button, choose *Control > Include (Include configuration file)* and pick `StreamingIdiot-RoomEQ.txt`. Save. Or open `config.txt` in Notepad and add the line `Include: StreamingIdiot-RoomEQ.txt`.

The exported file uses the same 32 filters as the plugin, scaled by **Strength**, with a preamp that lowers the volume by the largest boost so nothing clips. Re-export whenever you measure again; Equalizer APO picks up the change straight away. Don't use both at once: bypass Room EQ in your DAW while Equalizer APO is correcting the same speakers, or the correction is applied twice. Turn the correction off in Equalizer APO when you record or export audio from other apps.

Detailed settings:
- **Low Limit / High Limit:** bands outside your speakers' real range are left alone (they're shaded in the UI), so the EQ never tries to force bass out of small speakers.
- **Max Boost / Max Cut:** boosts are limited (6 dB by default) because deep dips from room reflections can't be fixed by boosting. Cuts can go deeper.
- Neighbouring bands are smoothed, and the EQ gains are fitted so the *combined* response of the filters hits the target. The chart's correction line shows that combined response, which is deeper than any single slider because neighbouring bands overlap.
- Spots are power-averaged: a deep dip at one spot counts for less than the peaks shared by every spot, which is what you want, because boosting into a dip mostly wastes headroom.

Notes:
- This corrects the frequency balance around your listening position. It can't fix timing problems or very narrow room-mode notches. Averaging 3–5 spots gives the most even result.
- Use it for monitoring only. **Bypass it when you render or export a mix**, because it's meant for your room, not your listeners.
- The EQ settings are saved with your project, like any other plugin settings.

**Presets** (pulldown in the header) choose how the correction is fitted, not the measurement itself: Studio Monitors, Desk Speakers, Laptop / Tiny Speakers, Living Room Hi-Fi, Boomy Room Fix, Cuts Only, Gentle Touch and Start Fresh. Each sets the target, the frequency range, max boost and cut, and strength. If you have already measured, the correction is re-fitted straight away, without measuring again.

## Mid Verb

A simple reverb that stays out of the lows and highs, so it adds space without mud or hiss.

- **The band window** shows where the reverb lives. Drag the two handles to set where the lows and the highs roll off (300 Hz and 5 kHz by default). Double-click a handle to reset it, or scroll over it to nudge it a semitone at a time.
- **Mix:** how much reverb you hear. **Length:** how long it rings out (0.3 to 10 s). **Pre-delay:** the gap before it starts, which keeps vocals clear. **Width:** how wide the reverb spreads.

Under the hood: pre-delay, then the band filter, input diffusion, an 8-line feedback delay network, and the band filter again (24 dB/octave outside the band overall), followed by stereo width and an equal-power mix.

**Presets** (pulldown in the header): Vocal Plate, Small Room, Studio Booth, Warm Hall, Big Cathedral, Drum Room, Telephone Space, Ambient Pad and Start Fresh.

## Voice Studio

A complete vocal chain in one plugin. The interface is the chain itself: eight stages in signal order, each with its knob and a live readout. A stage at zero is bypassed and goes dim.

1. **Clean:** removes hiss, fans, hum and room noise with RNNoise (a small neural-network noise suppressor), then gates what is left between words. The same knob also turns on a rumble cut (90 Hz) and a pop control that ducks the low end when a "p" or "b" hits. The tile shows how much noise is coming off and lights a voice lamp when it hears speech.
2. **De-ess:** softens sharp S and T sounds.
3. **Compress:** one knob for smooth vocal leveling with automatic make-up gain.
4. **Warmth:** gentle tube-style saturation.
5. **Tone:** Body (low shelf), Presence (4 kHz) and Air (11 kHz shelf), each +/-6 dB.
6. **Width:** turns a mono voice into stereo with two moving short delays added as side signal only, so the mono sum stays identical.
7. **Depth:** early reflections plus a slightly darker, quieter direct sound, to move the voice from right up close to further back.
8. **Reverb:** a vocal room, band-limited like Mid Verb (250 Hz to 7 kHz).

**Presets** (pulldown in the header): Podcast Voice, Livestream Mic, Noisy Room Rescue, Video Call Cleanup, Radio Announcer, Warm Narration, Gentle Polish, Singer: Pop Lead, Singer: Ballad, Far Away (effect) and Start Fresh. A preset sets every stage but leaves your Input and Output gain alone; the label shows "Custom" once you change anything.

**Detailed** view adds Low Cut, the S frequency, compressor Attack/Release, reverb Length/Pre-delay and the output Ceiling. Input and Output gain and meters sit at the bottom, with a peak limiter on the output.

Voice Studio runs 10 ms (480 samples) behind because RNNoise works in 10 ms frames; it reports this latency to the DAW so tracks stay aligned. RNNoise is tuned for 48 kHz sessions; it still works at 44.1 kHz, a little less precisely.

## Mid Echo

A tempo-synced echo that lives in the middle, so repeats never muddy the low end or add hiss.

- **The echo band** works like Mid Verb's band window: drag the low and high handles (300 Hz and 4 kHz by default). The repeats are filtered on the way in and again inside the feedback loop, so each one gets a little thinner and darker, like tape.
- **The echo map** shows every repeat at its real time and level. With **Ping-Pong** on, left repeats sit above the line and right repeats below it.
- **Tempo Sync** locks the time to your DAW's tempo (1/16 to 1 bar, including dotted and triplet values). Turn it off to set the time in milliseconds.
- **Presets** (pulldown in the header): Slapback, Vocal Quarter, Dotted Eighth, Ping-Pong Eighths, Tape Echo, Telephone Echo, Dub Throw, Subtle Space, Ambient Wash and Start Fresh.
- **Mix:** how loud the echoes are. **Feedback:** how many repeats. **Wobble:** tape-style drift in pitch. **Duck:** echoes step back while you are talking or playing, and come forward in the gaps.

## Upmixer

Turns a stereo file into 5.1 surround inside a room or outdoor space. Put it on a **5.1 track**: when you drop a stereo clip there, Audition places it on the front left and right channels, and Upmixer builds the other four. Anything already on the centre, LFE or surround channels passes straight through.

- **Center:** sound that is the same in both channels (usually voices and lead instruments) moves to the centre speaker, so dialogue stays anchored. Hard-panned sounds stay where they are.
- **Surround:** the uncorrelated part of the mix (room sound, reverb, wide pads) is sent to the rear speakers, delayed slightly (**Rear delay**) and decorrelated so it wraps around you instead of pulling the image backwards.
- **LFE:** bass below the **LFE below** crossover (60–150 Hz) goes to the subwoofer channel.
- **Room** and **Environment:** reflections from the space arrive from the directions they really would, in all five speakers, followed by a reverb tail. Rooms (Small Room, Studio, Living Room, Club, Concert Hall, Arena, Church) use wall reflections calculated from the room's size and where you stand. Outdoor spaces have no tail to speak of: Open Field is just the ground, Park and Forest have trees scattered around, City Street has buildings either side, Stadium has the stands all around, and Canyon has distant rock walls that echo back.
- **The space view:** drag the listener closer to the stage or further back (the same as the **Distance** knob). Further back means more room and less direct sound. The five speakers glow with their levels.
- **Width:** how wide the front stage is.
- **Hear as stereo:** folds the 5.1 result down to stereo so you can check it still works for people without surround speakers.
- **Presets:** Film Dialogue, Live Concert, Music Wide, Podcast in a Room, Club Night, Stadium Event, Cathedral Choir, Outdoor Park, City Street, Canyon Echo and Start Fresh.

Upmixer runs 1024 samples (about 21 ms at 48 kHz) behind and reports this latency to the DAW. Channel order is the standard L, R, C, LFE, Ls, Rs. The build applies a one-line patch to DPF (`patches/`) so a six-channel plugin is announced to the host as 5.1 rather than 6.0.

## The SI studio effects

Six everyday effects with the same look, each with a live glass screen and a preset list built on real-world settings. In your DAW they appear as **SI Chorus**, **SI Flanger**, **SI Delay**, **SI Reverb**, **SI Compressor** and **SI EQ**.

### SI Chorus
Up to four voices, each a short delay (4–30 ms) swept by its own LFO and spread across the stereo field. **Mix, Rate, Depth, Voices, Delay, Width, Feedback, Tone.** The screen draws every voice's sweep over one LFO cycle with a live playhead.
Presets: Classic Ensemble, Poly Synth I (0.5 Hz) and II (0.83 Hz) (the two speeds of the classic 80s synth chorus), Shimmer, Vocal Doubler, 12-String Guitar, Lush Pad, Rotary Slow (0.8 Hz, like a slow rotating speaker), Bass Chorus, Subtle Width.

### SI Flanger
A swept delay (0.1–10 ms, exponential sweep) mixed with the dry signal, with positive or negative feedback, stereo phase offset and a **Through-zero** mode that also delays the dry path so the sweep passes through it, like two tape machines. The screen draws the comb filter it is making right now, with faint curves at each end of the sweep.
Through-zero mode adds a fixed 10.5 ms of latency, which the plugin reports so your host lines it up.
Presets: Jet Plane, Tape Flange (Through-Zero), Slow Swirl, Metallic Comb, Hollow (Negative), Fast Wobble, Drum Bus Sweep, Stereo Spin, Subtle Motion.

### SI Delay
Full-range stereo delay, tempo-synced (1/32 to 1 bar, dotted and triplet) or free (1 ms to 2.5 s). Modes: **Stereo** (with a right-side **R Offset** of ±50%), **Ping-Pong** and **Mono**. Low and high cut inside the feedback loop, **Drive** for tape-style saturation, **Duck** to keep echoes out of the way while you talk or play. The screen shows each repeat at its real time, left above the line and right below.
Presets: Slapback (120 ms), Doubler (30 ms), Dotted Eighth (3/16), Quarter Note Echo, Ping-Pong Eighths, Triplet Bounce, Tape Echo (300 ms), Vocal Throw, Wide Stereo, Long Ambient.

### SI Reverb
Algorithmic reverb: early reflections, a four-stage diffuser and a modulated eight-line feedback delay network. **Decay** is set as RT60, the time for the tail to fall 60 dB, which is how acousticians describe real rooms. Also **Pre-delay, Size, Damping** (how fast the highs die), **Low Cut, Early** (reflections vs tail), **Diffusion, Width, Modulation** and **Freeze**. The screen draws the decay as level against time, with the reflections as spikes, the -60 dB point marked, and a second line for the highs.
Presets use typical RT60 values for each kind of space: Vocal Booth (0.3 s), Small Room (0.5 s), Studio Live Room (0.8 s), Drum Ambience (0.4 s), Vocal Plate (1.2 s), Classic Plate (1.8 s), Opera House (1.4 s), Concert Hall (2.0 s), Arena (3.5 s), Cathedral (6 s), Infinite Freeze Pad.

### SI Compressor
Soft-knee feed-forward compressor with peak or **RMS** detection, a sidechain high-pass (**SC Filter**) so the kick doesn't pump the mix, **Auto makeup** and a **Mix** knob for parallel compression. The screen shows the transfer curve with a dot riding it at the current level, the gain reduction over the last few seconds, and input/output meters.
Presets: Vocal Leveler (3:1), Broadcast Voice (4:1), Podcast Smooth (2.5:1, RMS), Opto-Style (slow), FET-Style (fast), Mix Bus Glue (2:1, 30 ms attack), Drum Smash (parallel), Bass Control, Mastering Gentle (1.5:1), No Pumping (SC 150 Hz), Peak Limiter (20:1). The "-style" presets use the attack and release ranges typical of those classic designs.

### SI EQ
High-pass and low-pass (12, 24 or 48 dB/octave Butterworth), low and high shelves, and three bells with Q from 0.1 to 18. Drag a handle on the curve for frequency and gain, scroll over a bell for its width, double-click to reset; the knobs below mirror every band.
Presets: Telephone (300 Hz–3.4 kHz, the standard phone band), AM Radio (200 Hz–5 kHz), Broadcast Voice, Podcast Clarity, Vocal Presence, De-Mud, Add Air, Loudness Contour (equal-loudness boost for quiet listening), Smile Curve, Kick Punch, Hum Notch 60 Hz (North America) and 50 Hz (Europe/Asia) with harmonics, Rumble Filter (30 Hz).

## SI Orbit

Psychoacoustic motion: makes a sound bounce around in space and drift behind the listener.

- **Doubled doubled:** two chorus voices per side (13/23 ms left, 17/29 ms right), each drifting at its own speed, so left and right never match.
- **Orbit:** flies the sound around your head along a **Path** (Circle, Figure 8, Front-Back, Spiral, Wander) at **Orbit Speed**, using the cues your ears use: the level difference between ears (up to ~12 dB), the timing difference (up to ~0.66 ms), head shadow on the far ear, and air absorption with **Distance**.
- **Behind:** as the path swings behind you, the sound takes on the tone of sound arriving from behind (duller around 4 kHz, a little fuller near 1 kHz and 11 kHz, after Blauert's directional bands) and left and right are made less alike. This is strongest on headphones; on speakers it mostly reads as very wide, outside the speakers.
- **Flange:** a crazy-slow flanger on each side (down to one sweep every 100 seconds), with left and right sweeping in opposite directions; its repeats stay between **Low Cut** and **High Cut**.
- **Two rooms:** a different reverb on each side; **L/R Skew** pulls them apart in size, decay and pre-delay. Lows and highs are kept out of both.
- **Chaos:** slow random walks that keep nudging the path, speeds, voices and room balance, so it never repeats.
- **Crazy Town:** the big button in the header throws every setting somewhere wild. Press it again for a new trip.
- **Mono check** folds the output to mono, because the behind tricks partly cancel in mono.
- **Presets:** Slow Halo, Behind You, Swirling Choir, Haunted Hall, Out-of-Body, Fly-by, Ghost Whisper, Seasick, Gentle Width, Start Fresh.

## Building

```bash
git clone --recursive <this repo>
make test                    # offline DSP tests
make                         # native build (Linux)
# Windows 64-bit from Linux:
make WINDOWS=true CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ AR=x86_64-w64-mingw32-ar WINDRES=x86_64-w64-mingw32-windres
```

Look: a dark StreamingIdiot theme matching the logo, with a signature colour per plugin (Audio Fixer orange, Room EQ cyan, Mid Verb purple, Voice Studio green, Mid Echo gold, Upmixer sky blue to pink, SI Chorus aqua to violet, SI Flanger pink to amber, SI Delay blue to aqua, SI Reverb lavender to ice, SI Compressor red to orange, SI EQ lime to blue, SI Orbit acid green to magenta). Each plugin has its own logo: a tilted gradient tile with speed streaks and a white glyph, after the StreamingIdiot camera. UI typeface: Bai Jamjuree (SIL Open Font License, see `common/fonts/`). Voice Studio includes RNNoise v0.1.1 (BSD-3-Clause, see `thirdparty/rnnoise/`).

Every push to GitHub builds the Windows plugins and the installer (`.github/workflows/build.yml`); they are under the run's **Artifacts**. Pushing a tag such as `v1.2.0` also publishes a GitHub Release with the installer and a zip, which is what the **Releases → latest** link points to. The installer script is `installer/StreamingIdiot.iss` (Inno Setup 6).
