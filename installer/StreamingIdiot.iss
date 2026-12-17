; StreamingIdiot plugin suite installer (Inno Setup 6)
; Built by GitHub Actions: iscc /DAppVersion=x.y.z /DSrc=<dist folder> installer\StreamingIdiot.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef Src
  #define Src "..\dist"
#endif

[Setup]
AppId={{6A1C2E57-5D0B-4D7E-9F3A-51A7E0C0B1D2}
AppName=SI VST Plugins
AppVersion={#AppVersion}
AppVerName=SI VST Plugins {#AppVersion}
AppPublisher=StreamingIdiot
AppPublisherURL=https://streamingidiot.com
AppSupportURL=https://github.com/leeerickson/SI-VST-Plugins/issues
DefaultDirName={commonpf64}\StreamingIdiot\Plugins
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=StreamingIdiot-Plugins-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=SI VST Plugins
; the suite's SI emblem from the Broadcast Tools icon family (mint-to-teal tile, knob glyph)
SetupIconFile=si-vst-plugins.ico
UninstallDisplayIcon={uninstallexe}
LicenseFile={#Src}\LICENSE.txt
InfoAfterFile={#Src}\AFTER-INSTALL.txt

[Types]
Name: "full"; Description: "All plugins, all formats"
Name: "custom"; Description: "Choose plugins and formats"; Flags: iscustom

[Components]
Name: "fmt"; Description: "Plugin formats"; Types: full custom; Flags: fixed
Name: "fmt\vst3"; Description: "VST3  (Adobe Audition, Premiere, most DAWs)"; Types: full custom
Name: "fmt\vst2"; Description: "VST2  (OBS Studio and older hosts)"; Types: full custom
Name: "fmt\clap"; Description: "CLAP  (Bitwig, REAPER)"; Types: full
Name: "plug"; Description: "Plugins"; Types: full custom; Flags: fixed
Name: "plug\si_voicestudio"; Description: "Voice Studio  -  Complete vocal chain: clean-up, de-ess, compression, tone, space"; Types: full custom
Name: "plug\si_audiofixer"; Description: "Audio Fixer  -  Repair and level speech: hum, noise, rumble, de-ess, loudness"; Types: full custom
Name: "plug\si_roomeq"; Description: "Room EQ  -  Measure your speakers with a mic and flatten them"; Types: full custom
Name: "plug\si_midverb"; Description: "Mid Verb  -  Reverb on the mid channel only"; Types: full custom
Name: "plug\si_midecho"; Description: "Mid Echo  -  Tempo echo on the mid channel only"; Types: full custom
Name: "plug\si_upmixer"; Description: "Upmixer  -  Stereo to 5.1 rooms and outdoor spaces"; Types: full custom
Name: "plug\si_orbit"; Description: "SI Orbit  -  Psychoacoustic sound that moves around and behind you"; Types: full custom
Name: "plug\si_leveler"; Description: "SI Leveler  -  Every song and clip at the same loudness"; Types: full custom
Name: "plug\si_limiter"; Description: "SI Limiter  -  True-peak safety limiter"; Types: full custom
Name: "plug\si_meter"; Description: "SI Meter  -  Loudness meter: LUFS, range, true peak, pass or fail for delivery"; Types: full custom
Name: "plug\si_harmony"; Description: "SI Harmony  -  Natural backing-vocal harmonies from your lead vocal"; Types: full custom
Name: "plug\si_tune"; Description: "SI Tune  -  Pitch correction to a key, MIDI notes or the chords of a track"; Types: full custom
Name: "plug\si_chord_sender"; Description: "SI Chord Sender  -  Lets SI Harmony follow any track, no routing"; Types: full custom
Name: "plug\si_talkover"; Description: "SI Talkover  -  Makes room in the music for your voice, only where it needs it"; Types: full custom
Name: "plug\si_chorus"; Description: "SI Chorus  -  Chorus"; Types: full custom
Name: "plug\si_flanger"; Description: "SI Flanger  -  Flanger with through-zero mode"; Types: full custom
Name: "plug\si_delay"; Description: "SI Delay  -  Delay"; Types: full custom
Name: "plug\si_reverb"; Description: "SI Reverb  -  Reverb"; Types: full custom
Name: "plug\si_compressor"; Description: "SI Compressor  -  Compressor"; Types: full custom
Name: "plug\si_eq"; Description: "SI EQ  -  Parametric EQ"; Types: full custom

[Files]
Source: "{#Src}\VST3\si_voicestudio.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_voicestudio.vst3"; Components: plug\si_voicestudio and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Voice Studio.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_voicestudio and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_voicestudio.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_voicestudio and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_audiofixer.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_audiofixer.vst3"; Components: plug\si_audiofixer and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Audio Fixer.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_audiofixer and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_audiofixer.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_audiofixer and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_roomeq.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_roomeq.vst3"; Components: plug\si_roomeq and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Room EQ.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_roomeq and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_roomeq.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_roomeq and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_midverb.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_midverb.vst3"; Components: plug\si_midverb and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Mid Verb.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_midverb and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_midverb.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_midverb and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_midecho.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_midecho.vst3"; Components: plug\si_midecho and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Mid Echo.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_midecho and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_midecho.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_midecho and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_upmixer.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_upmixer.vst3"; Components: plug\si_upmixer and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Upmixer.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_upmixer and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_upmixer.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_upmixer and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_orbit.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_orbit.vst3"; Components: plug\si_orbit and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Orbit.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_orbit and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_orbit.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_orbit and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_leveler.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_leveler.vst3"; Components: plug\si_leveler and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Leveler.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_leveler and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_leveler.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_leveler and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_limiter.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_limiter.vst3"; Components: plug\si_limiter and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Limiter.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_limiter and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_limiter.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_limiter and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_meter.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_meter.vst3"; Components: plug\si_meter and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Meter.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_meter and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_meter.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_meter and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_harmony.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_harmony.vst3"; Components: plug\si_harmony and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Harmony.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_harmony and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_harmony.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_harmony and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_tune.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_tune.vst3"; Components: plug\si_tune and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Tune.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_tune and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_tune.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_tune and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_chord_sender.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_chord_sender.vst3"; Components: plug\si_chord_sender and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Chord Sender.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_chord_sender and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_chord_sender.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_chord_sender and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_talkover.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_talkover.vst3"; Components: plug\si_talkover and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Talkover.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_talkover and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_talkover.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_talkover and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_chorus.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_chorus.vst3"; Components: plug\si_chorus and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Chorus.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_chorus and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_chorus.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_chorus and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_flanger.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_flanger.vst3"; Components: plug\si_flanger and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Flanger.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_flanger and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_flanger.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_flanger and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_delay.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_delay.vst3"; Components: plug\si_delay and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Delay.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_delay and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_delay.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_delay and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_reverb.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_reverb.vst3"; Components: plug\si_reverb and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Reverb.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_reverb and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_reverb.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_reverb and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_compressor.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_compressor.vst3"; Components: plug\si_compressor and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI Compressor.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_compressor and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_compressor.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_compressor and fmt\clap; Flags: ignoreversion
Source: "{#Src}\VST3\si_eq.vst3\*"; DestDir: "{commoncf64}\VST3\StreamingIdiot\si_eq.vst3"; Components: plug\si_eq and fmt\vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Src}\VST2\SI EQ.dll"; DestDir: "{commonpf64}\VSTPlugins"; Components: plug\si_eq and fmt\vst2; Flags: ignoreversion
Source: "{#Src}\CLAP\si_eq.clap"; DestDir: "{commoncf64}\CLAP\StreamingIdiot"; Components: plug\si_eq and fmt\clap; Flags: ignoreversion
Source: "{#Src}\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\StreamingIdiot\Plugin guide (README)"; Filename: "{app}\README.md"
Name: "{autoprograms}\StreamingIdiot\Uninstall SI VST Plugins"; Filename: "{uninstallexe}"
