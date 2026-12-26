# SI VST Plugins

<img src="installer/si-vst-plugins.png" width="96" alt="SI VST Plugins icon">

Twenty audio effect plugins (VST3, VST2 and CLAP on Windows and Mac, plus Audio Unit on Mac), built with [DPF](https://github.com/DISTRHO/DPF).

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

Uninstall from Settings → Apps → SI VST Plugins. Prefer to copy files by hand? The release also has a `.zip` with `VST3`, `VST2` and `CLAP` folders; copy them to the places above.

## Install (Mac)

1. From **[Releases → latest](https://github.com/leeerickson/SI-VST-Plugins/releases/latest)** download `StreamingIdiot-Plugins-…-macOS.pkg`.
2. Open it and follow the steps (click **Customize** to leave out formats). If macOS says it can't check the installer, right-click it and choose **Open**.
3. Rescan plugins in your host (Logic Pro and GarageBand find the Audio Units by themselves after a restart).

| Format | Installed to | For |
|---|---|---|
| Audio Unit | `/Library/Audio/Plug-Ins/Components` | Logic Pro, GarageBand, MainStage |
| VST3 | `/Library/Audio/Plug-Ins/VST3` | Audition, Premiere, most DAWs |
| VST2 | `/Library/Audio/Plug-Ins/VST` | OBS Studio, older hosts |
| CLAP | `/Library/Audio/Plug-Ins/CLAP` | Bitwig, REAPER |

Every plugin is universal (Apple Silicon and Intel), macOS 10.15 or newer. Room EQ, SI Talkover, SI Harmony and SI Tune take a sidechain input, so on Mac they come as VST3, CLAP and VST2 but not as Audio Units (use them in REAPER, Ableton Live, Bitwig, Audition or OBS; Logic only loads Audio Units). The release also has a `.zip` of the bundles to copy by hand. The Mac build is made by the `mac` job in `.github/workflows/build.yml`, which also checks every Audio Unit with Apple's `auval`. With the `MAC_CERT_P12_BASE64`, `MAC_CERT_PASSWORD`, `APPLE_ID`, `APPLE_APP_PASSWORD` and `APPLE_TEAM_ID` secrets (the same ones StreamScope uses) the plugins are signed with the Developer ID certificate and notarized; a "Developer ID Installer" certificate in the same .p12 also signs the .pkg.

### In every plugin
- **Smooth controls:** knob moves and automation glide over about 25 ms, so sweeping a filter or gain never zips or clicks.
- **Click-free bypass:** the host's bypass button fades over 20 ms and stays in time with the plugin's latency, so bypassing never causes a comb-filter blip.
- **Mono tracks:** the stereo plugins load on mono tracks as well as stereo (VST3).
- **Latency reported to the host** where a plugin needs it (Voice Studio, Upmixer, SI Leveler, SI Limiter, SI Harmony, SI Tune, and SI Flanger in Through-zero mode), so tracks stay lined up.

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

The Live tools (Clean, Smooth, Level) add no delay and do nothing at 0%. In the Detailed view you can set **Depth** (more of Weight's bass harmonics, without the octave below, for small speakers that can't play deep bass), the low-cut frequency, hum (Off / 50 Hz / 60 Hz), where the gate opens and how fast it closes, where S sounds sit, and how quickly Level rides.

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

**Presets** (pulldown in the header): Podcast Master, Livestream Mix, YouTube Loud, Live Voice, Gentle Music Master, Bass Boost, Bright and Airy, Broadcast -23, Lo-fi Warm, AI Song Polish (for Suno-style tracks: tames the fizzy top, −14 LUFS) and Start Fresh. Presets leave your Input and Volume alone.

## Room EQ

Measures each of your speakers in your room with sine sweeps and a measurement mic, then corrects them separately with precise parametric filters. Put it **last on the master bus**. The Simple view walks you through three steps (choose your mic, set the volume, measure) and then shows an analyzer screen: where your room is too loud (orange) or too quiet (purple), the correction (blue), the predicted result (green), the measured result after a check (gold), dips it deliberately left alone (hatched), and the target you picked (dashed). Switch the screen between **Both**, **Left** and **Right**. The top right shows how close the result is, for example *Predicted ±1.0 dB, 40 Hz to 16 kHz*.

1. Put a measurement mic (an omni like the Dayton EMM-6 or Behringer ECM8000, or a USB measurement mic such as the miniDSP UMIK-1 or Dayton UMM-6) at your listening position, at ear height, **pointing at the ceiling**. Use the mic's 90° calibration file if it came with one.
2. In step 1, click the mic box and **pick your USB measurement mic**. Room EQ opens it directly, so no routing is needed. (Or pick *DAW sidechain input* and route a mic track to the plugin's sidechain: in Reaper, use track routing to channels 3/4. In Cubase, Studio One, Ableton or FL Studio, use the plugin's sidechain selector. Don't monitor the mic track through the speakers.) The choice is saved with your project.
3. In step 2, pick the **speakers** Room EQ should play through (usually your audio interface's main outputs). In DAW sidechain mode it plays through your DAW's output.
   **Turn your monitor volume down first.** Click **Play test noise** and raise the speakers to a comfortable, moderately loud level (around 75–80 dB SPL). The mic meter should sit in the green.
4. Click **Measure my room** and keep the room quiet for about 15 seconds. Room EQ listens to the room's background noise for half a second, then sweeps a tone from 10 Hz to 21 kHz through the **left** speaker, then the **right**. Dividing what the mic heard by the sweep it sent gives each speaker's exact response, its timing and its polarity. Distortion is measured and cut out of the result, and the measurement holds up even with some background noise.
5. **Add more spots.** Move the mic about 30 cm (a foot) left, right, forward or back and click **+ Add a spot**. 5 or more spots is best (up to 9). The first spot, your listening position, counts double. Averaging makes the correction right across your listening area instead of at one exact point. **Start over** throws the spots away.
6. **Pick a target.** *Flat* aims for a perfectly even response. *Natural* (a good default) keeps a little extra bass and lets the top end slope down gently, which is how most people prefer speakers to sound in a real room. *Warm* does more of both. **Extra bass** adds a shelf on top of any target. Every change refits the correction instantly, with no new measurement.
7. **Check result** measures again, this time *through* the correction, and draws what the mic actually hears (gold) with its own ± figure. Click **Check another spot** from your other mic positions to average the check the same way as the measurement.

**How the correction works**

- **Each speaker gets its own filters** (up to 20), placed at the exact frequency, width and depth of each problem rather than on fixed bands.
- **Bass (below about 300 Hz) is corrected in fine detail**, because there the room's resonances dominate. Narrow cuts are allowed, while boosts are always kept broad, since narrow boosts ring and only work at one point.
- **Above that, only broad, gentle changes are made.** The measurement uses a frequency-dependent window: about 750 ms in the deep bass, shrinking to about 6 ms in the treble, so it follows what your ears hear. The ripple from nearby reflections changes with every head movement and isn't treated as something to fix.
- **Bass decay** shortens booming notes that keep ringing after the music stops. Each sweep also shows how long every bass resonance (room mode) below 200 Hz keeps sounding. A mode's ringing time is a property of the room, the same at every seat, so Room EQ can cancel it with a filter whose zeros sit exactly on the resonance and put back a shorter one (modal equalization). It adds no latency. The **Bass decay** knob sets how far: 0% leaves the ringing alone, 100% brings each mode down to about 0.2 s. The cut is never deeper than the peak stands out or than **Max cut**. Pink markers on the screen show each mode's ringing time before and after (for example *0.66 → 0.34 s*). It works on measurements made with this version or later. Cancelling sound with inverted copies only works like this in the bass: higher up, it only lines up within a few centimetres of the mic, so Room EQ doesn't try.
- **Dips EQ can't fix are left alone.** Many dips are cancellations: a reflection arriving out of step with the direct sound. Boosting one wastes amplifier power and fixes nothing. Room EQ spots them (narrow, deep, or different at every mic spot), marks them on the screen and tells you about them. Moving the speakers or your seat is the fix for those.
- **Level and timing.** If one speaker is louder, it's evened out (up to 3 dB). With **Align speakers** on (Detailed view), the nearer speaker is delayed so both arrive together. The screen tells you how many centimetres farther the other one is.
- **It warns you** if one speaker seems wired backwards, the room was too noisy, the speakers distorted, or the mic clipped.
- **Max boost, Max cut, Lowest note and Highest note** limit what it does. The 32 sliders in Detailed are now *your adjustments*, added on top of the automatic correction. Detailed also shows a one-line report: filters per speaker, level and delay changes, noise margin and distortion.

The measurements and the correction are saved with your project. Projects saved with older versions keep their old correction until you measure again.

**Surround Wrap (the Surround tab):** virtual surround on your two speakers, for one seat. Wide sounds, reverb and room ambience (the part of the mix that differs between left and right) are sent to virtual speakers beside you, behind you and above you, while the music still plays from your speakers as before. Centred sound, like voices, is untouched, and so is the mono fold-down apart from the added ambience.

How it works: sound from the side or behind reaches your two ears at slightly different times and levels, and that difference is how you hear direction. Room EQ builds those cues from a model of a head, then adds crosstalk cancellation: each speaker also plays an inverted copy of what the other speaker sends, timed to arrive at your far ear just as the other speaker's sound does, so each ear gets only its own cues. This cancellation only adds up at your two ears, which is why it works for one seat.

- **Surround Wrap:** how much (0% is off). **Behind** and **Above** set how much goes to those virtual speakers.
- **Speaker angle:** how far each speaker is from straight ahead, as you see it from your seat (30° for the usual equal-sided triangle, about 10° to 15° for speakers either side of a screen). Closer-together speakers give a steadier effect.
- **Seat:** *Focused* is strongest but needs your head centred and still; *Wide* is gentler and holds up if you lean.
- Sit centred between the speakers, facing them. Off-centre it sounds like a wide stereo rather than surround. Height is the least reliable direction and varies from person to person.
- It runs before the room correction, so the correction evens out the speakers it plays through, and it adds no latency to the music (the virtual speakers arrive 1 to 8 ms after it, like early reflections). The cancellation is limited to +6 dB and to 250 Hz to 7 kHz, so it never strains the speakers.
- Surround Wrap only affects audio that goes through your DAW. The Equalizer APO export carries the room correction only.

**Mic calibration:** measurement mics come with a calibration file that describes the mic's own small errors. For a Dayton Audio UMM-6, download yours from daytonaudio.com using the serial number on the mic. In Room EQ, click **Add mic file** in step 1 (or **Load mic file** in Detailed), then pick the file. Step 1 will show "Calibrated", and every measurement after that subtracts the mic's error. The file is saved with your project. It reads Dayton Audio, miniDSP UMIK, REW `.cal`/`.txt`, `.frd` and CSV files, including files with decimal commas. If the highs come out too bright or too dull after measuring, click **Flip sign** in Detailed: some makers publish the correction instead of the mic's own response.

**Use the correction for all of Windows (Equalizer APO):** Room EQ only corrects audio that passes through your DAW. To correct everything your PC plays (YouTube, Spotify, games, calls), export the correction to [Equalizer APO](https://sourceforge.net/projects/equalizerapo/), a free tool that applies an EQ to all Windows audio before it reaches the sound card. The exported file includes each speaker's own filters, level and delay.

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

A complete vocal chain in one plugin. The interface is the chain itself: nine stages in signal order, each with its knob and a live readout. A stage at zero is bypassed and goes dim.

1. **Clean:** removes hiss, fans, hum and room noise with RNNoise (a small neural-network noise suppressor), then gates what is left between words. The same knob also turns on a rumble cut (90 Hz) and a pop control that ducks the low end when a "p" or "b" hits. The tile shows how much noise is coming off and lights a voice lamp when it hears speech.
2. **Polish:** three knobs for the clean-up an editor usually does by hand. It uses the 10 ms Voice Studio already runs behind as look-ahead, so it acts before the sound plays.
   - **Mouth** finds lip smacks and mouth clicks (short, broadband bursts that stand well above the voice's own highs and then fall straight back) and takes the highs off for just those few milliseconds. Long S sounds and words starting from silence are left alone. The tile counts the clicks it has fixed.
   - **Breath** spots the breaths between phrases (noisy, unvoiced and well below the speech level) and turns them down, up to 20 dB at 100%, with quick, smooth fades.
   - **Ride** slowly rides the voice level towards a steady -20 dB before the compressor, up to 12 dB either way, so quiet and loud passages come in even. It holds its gain through pauses and breaths, so room tone isn't pulled up.
3. **De-ess:** softens sharp S and T sounds.
4. **Compress:** one knob for smooth vocal leveling with automatic make-up gain.
5. **Warmth:** gentle tube-style saturation.
6. **Tone:** Body (low shelf), Presence (4 kHz) and Air (11 kHz shelf), each +/-6 dB.
7. **Width:** turns a mono voice into stereo with two moving short delays added as side signal only, so the mono sum stays identical.
8. **Depth:** early reflections plus a slightly darker, quieter direct sound, to move the voice from right up close to further back.
9. **Reverb:** a vocal room, band-limited like Mid Verb (250 Hz to 7 kHz).

**Presets** (pulldown in the header): Podcast Voice, Livestream Mic, Noisy Room Rescue, Video Call Cleanup, Radio Announcer, Warm Narration, Edit-Ready Voice-Over (clicks out, breaths down, level ridden), Gentle Polish, Singer: Pop Lead, Singer: Ballad, AI Vocal and AI Backing Vocals (for vocals from Suno, Higgsfield and similar: they tame the harsh 7 kHz shimmer and add life only where it's missing), Far Away (effect) and Start Fresh. A preset sets every stage but leaves your Input and Output gain alone; the label shows "Custom" once you change anything. Sessions saved before Polish existed load with it off.

**Detailed** view adds Low Cut, the S frequency, compressor Attack/Release, reverb Length/Pre-delay, **Auto Air** and the output Ceiling.

**Auto Air** listens to how bright the voice is and adds fresh upper harmonics only when it's dull (a muffled mic, a dark AI vocal). A clear voice is left alone, and the overall level doesn't change. Input and Output gain and meters sit at the bottom, with a peak limiter on the output.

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
![SI EQ](docs/screenshots/si-eq.png)

**Live spectrum:** behind the curve, what's coming in (shaded) and what's going out (line), in third octaves, tilted +3 dB per octave so a typical mix looks about level.

**Dynamic bells:** give any bell a **Range** and it becomes dynamic. When its own band (the bell's frequency and width) gets louder than **Thresh**, the bell moves from its set gain by up to the Range: a minus range dips (harshness, boom, S sounds only when they happen), a plus range lifts. It starts moving at the threshold and reaches the full range 12 dB above it. **Attack** and **Release** set how fast. A dynamic bell shows its range as a bar on the curve with a ring where it is right now, and the curve moves with it. A range of 0 dB is a normal bell, exactly as before, so older sessions sound the same.

**Dynamics hear** (top right): the bells listen to this track, or to any track with an **SI Chord Sender** on it, with no routing. Put SI EQ on the music, a Chord Sender on the voice (sending as Mic, Host, Guest or Voice), and a dynamic bell at 2.5 kHz dips the music only while someone talks.

Presets: Telephone (300 Hz–3.4 kHz, the standard phone band), AM Radio (200 Hz–5 kHz), Broadcast Voice, Podcast Clarity, Vocal Presence, De-Mud, Add Air, Loudness Contour (equal-loudness boost for quiet listening), Smile Curve, Kick Punch, Hum Notch 60 Hz (North America) and 50 Hz (Europe/Asia) with harmonics, Rumble Filter (30 Hz), and dynamic ones: De-Harsh, Tame Boom, Soft De-Ess and Room for the Voice.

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

## SI Leveler

Brings every song, clip or video to the same loudness, so a quiet ballad and a loud pop master play at the same level without anyone riding a fader. It's made for **live playback**: events, recitals, OBS music beds, background music. Put it on the playback bus or OBS audio source.

- **Target** is set in LUFS, the loudness unit streaming services and broadcasters use. Presets cover Spotify/YouTube (−14), Apple Music and podcasts (−16), live events and dance recitals (−18), OBS music beds (−24), background music (−26), and EBU R128 (−23) and US A/85 (−24) broadcast. Genre presets: Classical & Choir (−18), Jazz, Ambient, Prog (−16), and Loud Dance (−12, with a −1.5 dBTP ceiling).
- It measures loudness the standard way (ITU-R BS.1770: K-weighting, 3-second short-term window) and moves the gain **slowly**: **Speed** is roughly how long it takes to settle on a new song. Cuts happen four times faster than boosts, and a sudden loud start is pulled down within about half a second.
- **It doesn't chase the wrong things.** Silence between tracks, pauses and fade-outs **hold** the gain where it is instead of pumping it up. Anything more than **Hold below** under the target (20 dB by default) also holds, so room noise never gets boosted.
- **Max boost** and **Max cut** limit how far it goes.
- **Peak protection** (on by default) runs a true-peak limiter at the end, so a boosted song never clips (−1 dBTP by default).
- The screen shows the last minute: what came in, what goes out against the target (with a ±1 LU band) and the gain it applied. It also says what it's doing: leveling, holding, or catching peaks.

Tested: its meter agrees with pyloudnorm (an independent BS.1770 meter) within 0.07 LU at 44.1, 48 and 96 kHz. Songs at −27 and −9 LUFS both end up within 0.5 LU of a −16 target, 10 seconds of silence moves the gain by 0.02 dB, and a 12-second fade-out moves it by 0.04 dB.

## SI Limiter

A transparent brickwall limiter for the very end of the chain. **Nothing passes the Ceiling**, including the "inter-sample" peaks that appear between samples when audio is played back or encoded to MP3/AAC. Ordinary sample-peak limiters miss these.

- **Ceiling** in dBTP (true peak). Presets follow the delivery specs: −1 dBTP for streaming services and EBU R128, −2 dBTP for US broadcast (A/85) and low bit rate MP3/AAC, and −3 for protecting live PA speakers. Genre presets: Loud Genres (−1.5 dBTP, for trap, metal, EDM and drum & bass, which overshoot more when YouTube streams them as Opus) and Classical & Jazz (gentle and slow).
- **Drive** pushes the level into the limiter for more loudness. **Release** sets how fast the gain comes back. **Auto release** lengthens it while the limiter works hard, which avoids pumping on dense music.
- **Stereo link** keeps the stereo image steady (100%), or lets each side limit on its own (0%).
- **Hear removed** plays only what the limiter is taking away, so you can hear whether it's working too hard.
- It looks 2 ms ahead, and its peak detector checks 8 points between every two samples. The latency (about 2.3 ms) is reported to your host or OBS.

Tested against an independent 16× oversampled meter: driven up to 16 dB into the ceiling, the true peak stays at least 0.05 dB under it. That includes a test tone whose real peak is 3 dB above its samples.

## SI Meter

![SI Meter](docs/screenshots/si-meter.png)

A loudness meter for checking a mix, a podcast or a stream before it goes out. Put it **last**, after SI Limiter. The audio passes through untouched.

- **Check against** (header) picks what you're delivering to, and the meter tells you whether you hit it: **Streaming** (-14 LUFS, Spotify, YouTube and Tidal), **Apple Music** (-16), **Podcast** (-16), **EBU R128** (-23, European TV and radio, ±0.5 LU), **US A/85** (-24 LKFS, US TV, ±2 dB, peaks under -2 dBTP), **Live Event** (-18) or **Custom** (your own target and ceiling, with the two knobs).
- **Integrated** is the loudness of everything since you started: the number delivery specs ask for. The verdict underneath says *On target*, how many LU too loud or quiet, or *Peaks over* if the true peak went past the ceiling.
- **Short-term** (3 s), **Momentary** (400 ms), **Loudness range** (how far apart the quiet and loud parts are, in LU) and **True peak max** (with the peaks between samples, like SI Limiter).
- **The screen** scrolls the last two minutes of short-term and momentary loudness against the target band.
- **Spectrum** in 1/3 octaves, and **Stereo correlation**: +1 is mono, around 0 is very wide, and below 0 means parts of the mix cancel when played in mono.
- **Players will turn it** shows what YouTube, Spotify and Apple Music do to your track when they normalise it. YouTube only turns loud tracks down. Spotify and Apple Music also turn quiet ones up, but only as far as the peaks allow.
- **Restart on play** (on by default) starts the integrated reading over whenever your DAW starts playing. In OBS, or to start over by hand, click **Reset**.

It measures the standard way (ITU-R BS.1770-4 and EBU R128: K-weighting, gated integrated loudness, and loudness range per EBU Tech 3342). Tested with the EBU's own test signals: Tech 3341 cases 1 to 4 read within 0.04 LU of -23 LUFS and Tech 3342 cases 1 to 4 give the exact loudness range, at 44.1, 48 and 96 kHz.

## SI Harmony

![SI Harmony](docs/screenshots/si-harmony.png)

Backing-vocal harmonies made from your lead vocal: up to **five voices**, each one in the same key and on the chords of the song, sung in a range a real backing singer would use.

**Where the chords come from (Chords from):**
- **MIDI track:** send a MIDI track with the chords to the plugin. Held notes are the chord; the lowest is the root.
- **Music track:** route the song's music (a WAV or stem) to the plugin's **sidechain** input. It hears the chords (major, minor, 7th, minor 7th, diminished) and the key as the song plays.
- **Key only:** set **Key** and **Scale**, and the harmonies stay in the key (diatonic thirds).
- **Auto** (default) uses MIDI while it plays, then the music track, then the key.

In Adobe Audition (no MIDI tracks), use the music track: add SI Harmony to the vocal track, then send the music track to the plugin's sidechain. In OBS, the key only mode works without any routing.

**The stage:** the lead singer stands front and centre, and each harmony voice is a singer in its own colour. Drag a singer left or right to place it in the stereo field, or toward the back to put it further away: a singer at the back is about 5 dB quieter in the dry sound, with more of it in the room (the Blend verb). Put the choir in the back rows and keep a close harmony at the front.

**Listen to (pick the chord track from inside the plugin):** put **SI Chord Sender** on any track (the music, a piano, a guitar) and choose its name, such as "Piano". In SI Harmony, the **Listen to** menu at the top right lists every sender that's playing, and you just pick one. No sidechain routing. The screen then says "Following Piano (SI Chord Sender)", or warns you if that sender isn't there. This works in Audition, and also in DAWs that run plugins in separate processes. Presets don't change Listen to, Chords from or the key.

**Each voice:**
- **Part:** Auto, Above, Above 2, Below, Below 2, Octave down, Unison (a double) or **Root (bass)**, which sings the chord's root under everything, the way a barbershop or gospel bass does. Auto gives voice 1 the part above, voice 2 the part below, voice 3 the next one up, voice 4 the next one down and voice 5 the root.
- **Voice:** Auto keeps your own voice; Soprano, Alto, Tenor, Baritone or Bass change the voice's size (formants) and keep the part in that voice's range.
- **Level** sets its volume.
- **Offset** makes it human: the voice comes in a few milliseconds late, and its pitch drifts a few cents, a little differently for each voice.

**Tuning:** **Equal** tunes like a piano. **Ring (just)** tunes each harmony pure against the chord (a major third about 14 cents lower, the barbershop seventh 31 cents lower), so the chord locks and rings the way an a cappella group sounds. Use Equal when a piano or guitar is playing the same chords.

**Vibrato:** at 100% the harmonies move with the lead's vibrato. Turn it down and they hold steady notes under it, as choir and barbershop backing singers do. They still follow the lead's intonation and slides.

**Lead Focus** is an EQ on the harmonies that listens to the lead:
- Toward **Pop**, it notches the harmonies where the lead's words live (1.8 to 4.6 kHz), at the band where they clash most. It digs in while the lead sings and lets go in its gaps, with a gentle presence dip on top, so the lead stands out without turning the stack down. The screen shows the cut, for example "Lead pops: −4.3 dB at 1.8 kHz".
- Toward **Blend**, it matches the harmonies' tone to the lead's across eight bands (up to ±6 dB), undoing the brightness or darkness that voice changes and thickening add, so the stack and the lead sound like one group.
- At Neutral it's off. Tested: Pop cuts the harmonies 4.5 dB in the clash band while leaving everything under 300 Hz within 0.4 dB, and Blend halves the tone difference between soprano harmonies and the lead.

**Synth voices (vocoder):** every harmony voice can stay your real, pitch-shifted voice, become a synth that sings your words on the same note, or any blend of the two. Flip the **Synth voices** switch, then set each voice:
- **Voice / Synth** is that voice's mix: 0% is the real sung harmony only (fully human), 100% is the synth only. It's an equal-power blend and the synth is matched to the voice's level, so moving it doesn't change the loudness. With the switch off, every voice is fully human.
- **Synth** picks the sound the synth starts from: **Warm** (two soft detuned saws with a sub an octave down, rolled off), **Bright Brass** (saws and a pulse through a filter that opens with a bite on each new note, then settles) or **Wide Swirling** (three detuned saws a side through a slow phaser, the two sides moving against each other, so it fills out the stereo).

The synth plays the voice's harmony note, so it follows the same chords as the harmonies (MIDI track, music track, SI Chord Sender or the key). Click **Synth** at the top of the stage panel for the synth page:

![SI Harmony synth page](docs/screenshots/si-harmony-synth.png)

| Engines (mix them with their levels) | What it does |
|---|---|
| Vocoder | 16 bands follow your voice and shape the synth. **Formant** slides them up or down (±12 semitones) for a smaller or bigger mouth. |
| Talkbox | Fits a model of your mouth 200 times a second and plays the synth through it, like a synth piped into your mouth through a tube. **Mouth** sets how detailed it is: low is hollow and muffled, high is clear. |
| Robot | A coarse 8-band vocoder on a buzzy pulse that jumps straight between notes, its levels stepping every 12 ms. **Crunch** lowers the sample rate and bit depth. |
| Vowel | The synth through the formants of a vowel (**Vowel** morphs ah, eh, ee, oh, oo), following your loudness, with **Breath** noise through the same mouth. |

Each engine is matched to the voice's level, so turning several up blends them instead of making it louder. The **effects** run on the whole synth (not on the sung voices), in this order: **Drive** (a soft clipper that bites the same at any level), **Filter** (left is low-pass, right is high-pass), **Ring** (ring modulator, with **Ring freq**), **Chop** (a rhythmic gate in time with your session, at 1/8, 1/16 or 1/32), **Chorus** and **Delay** (a dotted-eighth ping-pong, in time with your session). Without a host tempo they run at 120 BPM.

For a classic vocoder, set a voice's **Part** to Unison (it plays your own note) and turn the **Lead** down. All five synths with every engine and effect on use about 6% of one CPU core; with the switch off, nothing changes.

**The whole stack:** **Thickness** adds unison copies of every voice, from a small group to a huge choir. **Soften** rolls off the high end of the harmonies so they sit behind the lead. **Blend verb** puts the harmonies (not the lead) in a Mid Verb space. **Harmonies** and **Lead** set the mix; turn the lead down to print a harmony-only track.

How it works: it tracks the lead's pitch, and a harmony note is chosen from the chord (or, on passing notes, a diatonic step in the key). No two voices land on the same note, and none sits a step away from the lead. Each voice is resynthesised one vocal cycle at a time (PSOLA), so it keeps the lead's timing, vibrato, slides and vowels. Consonants pass through softer. The plugin looks 0.3 s ahead so it knows each chord before the harmony needs it. That latency is reported to your host, so everything stays lined up. It uses about 3% of one CPU core.

**Presets** follow how each style is sung: Pop Backing, Three-Part Stack, Country Third Above, Bluegrass Trio, Barbershop Quartet, Gospel Choir, Doo-Wop Oohs, R&B Stack, A Cappella Group, Worship Pads, Female and Male Backing Singers, Octave Down Double, Lead Doubles, Vocoder Lead (you as a synth with the chords, no dry lead), Synth Brass Section, Swirling Synth Pad, Talkbox Funk, Robot Voice, Vowel Choir Pad, Glitch Chop, Voice + Synth Blend, Harmonies Only and Start Fresh.

It sounds like a good studio harmonizer, not like separate singers: every voice comes from the same performance. A clean, dry, solo vocal works best.

## SI Tune

![SI Tune](docs/screenshots/si-tune.png)

Pitch correction for a vocal. It hears the note you're singing, picks the note you meant, and moves you onto it, from barely-there to the hard, stepped effect.

- **Key** (Auto, or C to B) and **Scale** (Chromatic, Major, Minor, Major and Minor Pentatonic, Blues, Harmonic Minor, or Custom). Auto takes the key from the music track when there is one, otherwise from the notes you've sung so far (it needs a couple of seconds of singing). Pick a minor-type scale with Auto and it uses the relative minor of a major key it hears, and the other way round.
- **Tune to:** **Key & Scale**; **MIDI Notes** (hold notes on a MIDI track routed to SI Tune and the voice goes to them; between them it uses the key); or **Chords** from a music track on the sidechain or from an **SI Chord Sender** chosen in **Chords from**: a chord tone wins whenever you're within a semitone of one, the key's scale otherwise.
- **Keyboard:** lights the notes it tunes to right now and outlines the one it's aiming for. Click a key to make your own set (it switches to Custom, starting from the notes that were lit).
- **Speed:** how fast it pulls you onto the note. 0 ms snaps straight there (the robotic, stepped sound); 20 to 60 ms is tight but natural; 100 ms and up lets slides and note starts through.
- **Amount:** how far it pulls (100% = right on the note). **Keep Vibrato:** at 100% only the centre of each note is moved, so your vibrato stays; at 0% the pitch is held flat on the note. **Mix:** blends in the untouched voice.
- **Screen:** the last six seconds of your pitch (thin line) and the tuned pitch (bright line) over lanes for the allowed notes, the note it's aiming for, how many cents it's pulling, the key in use and the chord it hears.
- **Presets:** Natural, Gentle Touch-up, Tight Pop, Backing Vocals, Live Stream Singer, Hard Tune (effect) and Subtle Blend. Presets change the feel only, never your key, scale, notes or routing.

How it works: the same pitch tracker as SI Harmony (YIN), then the voice is rebuilt one vocal cycle at a time (PSOLA) at the new pitch. Formants stay put, so the voice keeps its size, and stereo vocals stay stereo. S, T and breath sounds pass through untouched. It looks 55 ms ahead, reported to your host so tracks stay lined up; that's fine for mixing and streams with the delay compensated, but too much to monitor through while singing. It uses about 1% of one CPU core, a little more while it listens to music for chords.

Tests (`make test`): notes 30 to 40 cents off land within 0.1 cent at 44.1, 48 and 96 kHz; Amount 50% does half; F# in C major goes to G and a Custom set to its note; a new note is reached within 45 ms; vibrato is kept (100%) or flattened (0%); MIDI and chord following pick the right notes; Auto finds an A minor tune from the voice and G major from music; noise and Mix 0% pass bit-exact.

## SI Chord Sender

![SI Chord Sender](docs/screenshots/si-chord-sender.png)

The partner to SI Harmony, SI Talkover and SI Tune (Chords). Put it on the track you want SI Harmony to follow and choose a name in **Send as** (Music, Full Mix, Piano, Keys, Acoustic or Electric Guitar, Bass, Strings, Pads, Synth, Organ, Band, or Track A to D). Then choose that name under **Listen to** in SI Harmony. For SI Talkover, put it on your mic and choose **Mic**, **Host**, **Guest** or **Voice**.

- The audio passes through untouched, with no latency.
- It shows the chord and key it hears on its track, the track level, and a green light when an SI Harmony is listening.
- It shares the track over the computer's shared memory, so it works across tracks, buses and even plugin sandboxes on the same computer. If two senders use the same name, SI Harmony follows the first one.

## SI Talkover

![SI Talkover](docs/screenshots/si-talkover.png)

Keeps every word clear over a music bed without turning the music down. Put it on the **music**. While someone talks, it cuts the music only in the frequency bands where the voice is, by just enough to keep the words on top. The beat, the bass and the cymbals carry on, and the music comes back as soon as the talking stops.

**Where the voice comes from (Voice from):**
- **An SI Chord Sender on the mic (no routing, works in OBS):** add SI Chord Sender to your mic (in OBS: right-click the mic source, then Filters, then VST 2.x Plug-in) and set its **Send as** to **Mic** (or Host, Guest, Voice). Then pick that name in SI Talkover's **Voice from**. The screen says *Hearing "Mic"* when it's connected. Two hosts? Give each mic its own name and use one SI Talkover per music source.
- **Sidechain:** in a DAW, route the voice track to SI Talkover's sidechain input and pick **Sidechain**.

**The controls:**
- **Amount:** the most it will cut any band (9 dB by default).
- **Clarity:** how far the voice should sit above the music in each band. More is clearer, less keeps more of the music.
- **Duck:** an extra drop of the whole music bed while talking, like a classic radio ducker. Set Amount to 0 and Duck to 10–12 dB for exactly that.
- **Voice above:** how loud the mic must be to count as talking, so room noise and keyboard clicks don't trigger it.
- **Attack** and **Release:** how fast the music steps back when you start talking, and how slowly it comes back.
- **Hear removed:** plays only what Talkover takes out of the music.

**The screen:** six bands of the music from 200 Hz to 6.4 kHz, with the voice's level in each as a line, and the bite taken out for it in red. On the right: whether someone is talking, where the voice comes from, and the last ten seconds of how far the music stepped back.

**Presets:** Podcast Music Bed, Livestream Music, Video Voice-over, Gentle, Strong, Event Announcer, Radio DJ Duck and Start Fresh. Presets leave Voice from alone. No latency.

Tested: with a voice and music at similar levels, the music's 800 Hz and 1.6 kHz bands drop 8–9 dB while talking and the bass under 100 Hz stays within 0.3 dB. With the voice already 25 dB over the music it cuts under 0.1 dB, and two seconds after the talking stops it's back within 0.2 dB.

## Building

```bash
git clone --recursive <this repo>
make test                    # offline DSP tests (incl. mono-fold checks of the wide plugins)
make wasm                    # Audio Fixer, Mid Verb and Room EQ as app modules for the Recital Show Player (wasm/README.md)
make xcheck                  # SI Leveler's loudness against pyloudnorm (needs numpy, pyloudnorm)
make                         # native build (Linux)
# Windows 64-bit from Linux:
make WINDOWS=true CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++ AR=x86_64-w64-mingw32-ar WINDRES=x86_64-w64-mingw32-windres
```

Look: a dark StreamingIdiot theme matching the logo, with a signature colour per plugin (Audio Fixer orange, Room EQ cyan, Mid Verb purple, Voice Studio green, Mid Echo gold, Upmixer sky blue to pink, SI Chorus aqua to violet, SI Flanger pink to amber, SI Delay blue to aqua, SI Reverb lavender to ice, SI Compressor red to orange, SI EQ lime to blue, SI Orbit acid green to magenta, SI Harmony rose, SI Meter amber to cyan, SI Talkover periwinkle to pink, SI Tune turquoise to coral). Each plugin has its own logo: a tilted gradient tile with speed streaks and a white glyph, after the StreamingIdiot camera. UI typeface: Bai Jamjuree (SIL Open Font License, see `common/fonts/`). Voice Studio includes RNNoise v0.1.1 (BSD-3-Clause, see `thirdparty/rnnoise/`). Genre loudness targets, the AI-vocal polish settings, the dull-voice exciter and the mono-fold check follow [bitwize-music](https://github.com/bitwize-music-studio/claude-ai-music-skills) (CC0), and the harmony styles its genre notes.

Every push to GitHub builds the Windows plugins and the installer (`.github/workflows/build.yml`); they are under the run's **Artifacts**. To publish a release, go to **Actions → Build plugins → Run workflow** (leave *publish* ticked) on the `main` branch: it builds everything and publishes a GitHub Release named after the version in `common/Version.hpp` (for example `v1.4.0`), with the installer, a zip and the three app modules (`si-audio-fixer.wasm`, `si-mid-verb.wasm`, `si-room-eq.wasm`, which the Recital Show Player offers as an effects update). That's what the **Releases → latest** link points to. It refuses to overwrite a version that's already out, so raise the version first for a new release. Pushing a tag such as `v1.5.0`, or creating a release on github.com, works too. The installer script is `installer/StreamingIdiot.iss` (Inno Setup 6).
