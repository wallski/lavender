# lavender

A Counter-Strike 2 internal cheat focused on legit play. It is a Windows x64 DLL with an ImGui menu.

## Features

### Legit

- Aimbot: aim key, FOV, smoothing, humanize, team check, target priority (crosshair, lowest HP, distance), selectable hitboxes with multipoint.
- Triggerbot: trigger key, on-target delay, hitboxes, team check.

### Visuals

- Chams: color, material presets (Matte, Flat, Glow, Outlines, Bloom), occluded rendering toggle, team check.
- ESP: box (styles, corner length, outline, fill, separate visible and occluded colors) and skeleton with debug bones.
- Info: health bar (position, static or gradient, value), ammo bar, player name, spectator list, and a movable now-playing card that shows the current Spotify track and its progress.
- Radar: reveals enemies on the radar.
- Backtrack: renders recent lag compensation records, with max ticks, thickness and colors.
- Removals: flash and smoke.
- Skybox: replace the current sky with one from a preset list.
- Bomb timer: defuse timer, bomb site, text size.
- Third person: toggle key and camera distance.
- FOV circle.

### World

- Fog: gradient fog with density, anisotropy, draw distance and color.
- Bloom, gamma and depth of field adjustments.
- Weather: snow, rain or stars, with wetness and wind controls.
- Bullet tracers with custom color and duration.
- Grenade trajectory: bounce points, landing marker, and a smoke or fire area preview that follows the grenade in flight and stays on the ground after it lands. Smoke and fire use separate colors, and line thickness is adjustable.
- Grenade helper: user-made spots per map, each with one or more aim points (type, pitch, yaw, throw note). Draws the spot radius, aim lines and labels. Add spots with F4 and delete with F6. Spots are created and stored by the user.

### Movement

- Quick peek: saves your position, moves you back to it, draws a ring at the saved spot, and releases movement once you are back. Toggle or hold, configurable key and ring color.
- Auto strafer and air strafer.
- Bunny hop: experimental and currently unreliable.

### Fun

- Blackjack, European roulette, and Texas Hold'em against three bots. All three run locally and have no effect on the game.

### Config

- Menu key (default DELETE), config save, load and delete, saved as plain text files.

## Requirements

- Windows 10 or 11, x64.
- Counter-Strike 2.
- Visual Studio 2026 with the v145 toolset and Windows SDK 10, for building.
- A CS2 dump in `a2x/output/offsets.json`. The included dumper can regenerate it when the game updates.

## Building

1. Open `lavender.slnx` (or `lavender.vcxproj`) in Visual Studio.
2. Select `Release` and `x64`.
3. Build the project.

A pre-build step runs `tools/generate_offsets.ps1` and writes `src/config/GeneratedOffsets.h` from the dump. The build stops if the dump is missing.

Output: `build/x64/Release/lavender.dll`.

From a shell:

```
"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe" lavender.vcxproj /p:Configuration=Release /p:Platform=x64 /m
```

If you use a different Visual Studio version or a different install path, adjust the toolset or the MSBuild path.

## Usage

- Inject `build/x64/Release/lavender.dll` into `cs2.exe`. No injector is included.
- Recommended injector: Extreme Injector, using Manual Map. Erase PE headers and Hide Module are optional.
- Press DELETE to open the menu. The key can be changed in the Config tab.
- A log is written to `lavender_log.txt` next to the DLL.

## Configuration

- Configs: `%USERPROFILE%\Documents\lavender\configs\<name>.lav`
- Grenade helper spots: `%USERPROFILE%\Documents\lavender\nadeHelper\<map>.txt`

The grenade helper starts with no spots. The old built-in list was removed because it was outdated and did not match the current maps.

## Notes

- Offsets are tied to the CS2 build the dump was taken from. Re-dump after a game update.
- Bunny hop is known to be unreliable and is not being worked on.

## Repository layout

```
src/
  dllmain.cpp        DLL entry, initialization, hooks
  config/            generated offsets and offset config
  core/
    config/          config save and load
    features/
      combat/        aim, triggerbot, lag compensation
      fun/           blackjack, roulette, poker
      movement/      quick peek, strafers, bunny hop
      visuals/       chams, ESP, glow, backtrack, removals, skybox,
                     world, effects, radar, third person, bomb timer,
                     grenade, grenade helper
    hooks/           Present, CreateMove, VMT and inline hooks
    interfaces/      interface manager
    memory/          pattern scanning and offset manager
    systems/         entities, bones, hitboxes, prediction, tracing, view
  render/            menu, widgets, style
  sdk/               entity definitions
ThirdParty/          ImGui and fonts
tools/               offset generation script
a2x/                 dumper and its output
```

## License

MIT. See [LICENSE](LICENSE).

Not affiliated with Valve. Use at your own risk.