# BassForge

A bass chain that listens to your bass and your kick, then sets itself up.

## Build it on GitHub
1. Make a new repository (separate from DrumForge).
2. Upload `CMakeLists.txt`, the `Source` folder and the `Tests` folder. Keep the folders intact.
3. Add file > Create new file, name it `.github/workflows/build.yml`,
   paste in the contents of `build.yml` from this folder, and commit.
4. Open the Actions tab. When the run is green, download BassForge-Windows or
   BassForge-macOS under Artifacts.

To build locally instead: `cmake -B build -DCMAKE_BUILD_TYPE=Release` then
`cmake --build build --config Release`.

## Install
- Windows: copy `BassForge.vst3` to `C:\Program Files\Common Files\VST3`
- macOS: copy to `/Library/Audio/Plug-Ins/VST3` (AU goes in `.../Components`). If it will not load:
  `sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/BassForge.vst3`

## Route the drums into the sidechain
A separate kick track is cleanest. The whole drum bus (with DrumForge) also works,
because the trigger only listens from about 35 to 110 Hz. Floor toms can trigger it too.

- Reaper: give the bass track 4 channels, then send the kick/drum track to channels 3/4.
- Ableton Live: unfold the sidechain section of the device and choose the kick/drum track.
- Logic: pick the track or bus in the Side Chain menu at the top of the plugin window.
- Cubase: activate side-chaining in the plugin window header and choose the source.
- FL Studio: sidechain the drum mixer track to the bass track, then assign it to the
  plugin's sidechain input in the wrapper settings.

## Use
1. Put it first on the bass track and feed it a clean DI (turn off other amp sims and distortion).
2. Pick a style, loop your loudest section, press "Learn bass and kick", press play.
3. The panel should say the drums are connected and show the kick frequency.
4. "Hear the trigger" plays what the ducking is reacting to.
5. Press Learn again if you change the kick level a lot.

## What it does
- Auto input level and tone-match EQ
- Split low/high compression, set from how uneven your low notes are
- Grind: distortion on the upper range only, so the low end stays clean
- Clank, Mids and Low controls
- Kick ducking: lows only, kick frequency only, or the whole bass
- Soft ceiling and level-matched compare

Output is mono. It adds about 9 ms of delay, which your DAW compensates on playback,
so use it for mixing rather than monitoring while you record.

The styles are hand-tuned interpretations, not measurements of those bands' records.
Built on JUCE 9 (AGPLv3 or commercial licence).
