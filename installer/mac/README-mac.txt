StreamingIdiot Plugins for macOS
================================

Easiest: open StreamingIdiot-Plugins-<version>-macOS.pkg and follow the steps. It installs, for all users:
  VST3        /Library/Audio/Plug-Ins/VST3
  Audio Unit  /Library/Audio/Plug-Ins/Components   (Logic Pro, GarageBand, MainStage)
  CLAP        /Library/Audio/Plug-Ins/CLAP
  VST2        /Library/Audio/Plug-Ins/VST
Click "Customize" in the installer to leave out formats you don't use.

By hand: unzip the .zip and copy the folders' contents to the places above (or to the same folders under
~/Library/Audio/Plug-Ins for just your account). Then restart or rescan plugins in your host.

Room EQ, SI Talkover, SI Harmony and SI Tune have no Audio Unit version (they need a sidechain input):
use their VST3, CLAP or VST2 version.

Every plugin is universal: it runs natively on Apple Silicon and Intel Macs, macOS 10.15 or newer.

If macOS says it can't check the installer (builds that aren't notarized yet): right-click the .pkg, choose
Open, then Open again.

Room EQ measures with a microphone: macOS asks the host app (Logic, Reaper, OBS...) for microphone access
the first time. If you said no, allow it in System Settings > Privacy & Security > Microphone.
