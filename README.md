# lavender

A Counter-Strike 2 internal cheat focused on legit play. It is a Windows x64 DLL with an ImGui menu, delivered by a small self-contained loader that manual-maps an embedded copy of the DLL into the game.

## Features

### Loader

- License key sign-in with an optional "remember me", so the key only has to be entered once. Credentials are stored obfuscated in `lavender_loader.ini` next to `loader.exe`.
- One-click inject that runs the whole flow automatically: find (or launch) Steam, find (or launch) CS2, wait for `client.dll` plus a short settle, then map the payload.
- Manual mapping only, with the PE headers erased and the module hidden afterwards.
- Single instance, and it refuses to inject a second copy into the same `cs2.exe`.
- After a successful inject the window hides to the background. There is no tray icon; relaunch `loader.exe` to bring it back.
- Slim 600x340 glass window with a real blurred backdrop and macOS-style window controls.

### Combat

Legit settings are split into per-weapon groups (pistol, SMG, rifle, shotgun, sniper, LMG), each with its own configuration.

- Aimbot: enable, aim key, activation (hold, toggle, always), FOV, smoothing, team check and "visible only".
- Humanize: adjustable amount.
- Silent aim: enable, FOV and auto shoot.
- Hitboxes: selectable head, neck, chest, stomach and pelvis, plus multipoint with adjustable scale and target priority (crosshair, lowest HP, distance).
- Triggerbot: enable, trigger key, activation, team check and head-only.
- Trigger timing: delay in milliseconds and hitchance.
- Trigger hitboxes, autowall with a minimum damage, and seed trigger.

### Visuals

- Chams: enemy, team, local, local weapon and their ragdolls, each with up to three layers (primary, secondary, overlay). Every layer has its own material, color and occluded toggle.
- Materials: matte, flat, glow, outlines, bloom, liquid, metallic, electric, distortion, hologram and pearl, several with occluded variants.
- Glow: per-target glow color, including ragdolls.
- ESP: box (full or corner style, outline, fill, separate visible and occluded colors), skeleton (visible and occluded colors, thickness, debug bones), weapon (names, real in-game icons, or icon plus name) and flags (money, armor, kit, scoped, defusing, flashed, ping, distance).
- Offscreen indicators with adjustable radius, size and colors.
- Info: health bar (left, top or bottom, static or gradient, numeric value), spectator list, ammo bar and player name.
- Backtrack: renders recent lag compensation records, with max ticks, thickness and colors.
- Items: per-group item chams and glow for pistols, SMGs, rifles, shotguns, snipers and other items, plus a world item overlay (name, distance, max distance, color).
- Removals: flash and smoke.

### World

- Skybox: replace the current sky with one from a preset list.
- Fog: gradient fog with density, anisotropy, draw distance and color.
- Bloom, gamma and depth of field adjustments.
- Weather: snow, rain or stars, plus wetness and wind (strength, direction, turbulence).
- Bullet tracers with custom color and duration.
- Death effect: a fading particle burst on the enemy you kill, with a custom color.
- Grenade trajectory: bounce points, landing marker, and a smoke or fire area preview that follows the grenade in flight and stays on the ground after it lands. Line thickness is adjustable.
- Grenade helper: user-made spots per map, each with one or more aim points. Draws the spot radius, aim lines and labels, with per-grenade filters and colors. Add spots with F4 and delete with F6. Spots are created and stored by the user.

### Movement

- Master switch, plus bunny hop and auto strafe, each with its own key and activation mode.
- Quick stop, slow walk and quick peek (saves your position, moves you back to it, and draws a ring at the saved spot).
- Moonwalk, fast ladder, edge stop and duck peek.
- Jump bug, edge jump (with a safety toggle) and jump styles (mini jump, long jump with adaptive and stop conditions, crouch hop).
- Pixel surf, edge bug (method, ticks, camera lock, drawn path and assist chance).
- Block bot with on-key or auto modes, auto jump and a drawn ring.
- Overlays: movement indicators, velocity HUD, pixel finder and hit feedback (sounds and chat lines, with volume controls).

### Skins

- Per-team loadouts for weapons, knives, gloves and agents, with live previews.
- Weapon finishes browsable by rarity with search, plus a wear and seed slider per weapon.
- Knife models, gloves and glove finishes, and agents.

### Config

- Menu key (default INSERT), unload key (default END), accent color.
- Save, load and delete named configs, stored as plain text files.
- Panic button that disables every feature at once.

## Requirements

- Windows 10 or 11, x64.
- Counter-Strike 2.
- Visual Studio 2026 with the v145 toolset and Windows SDK 10, for building.
- A CS2 dump in `a2x/output/offsets.json`. The included `cs2-dumper.exe` can regenerate it when the game updates.

## Building

Build the cheat first, then the loader. The loader packs the freshly built DLL, so building it before `lavender.dll` exists fails on purpose.

1. Open `lavender.slnx` in Visual Studio, or use the `MSBuild` commands below.
2. Select `Release` and `x64`.
3. Build `lavender.vcxproj` first, then `loader.vcxproj`.

From a shell:

```
"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe" lavender.vcxproj /p:Configuration=Release /p:Platform=x64 /m
"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\amd64\MSBuild.exe" loader.vcxproj /p:Configuration=Release /p:Platform=x64 /m
```

Adjust the toolset or the MSBuild path if you use a different Visual Studio install.

`lavender.vcxproj` runs `tools/generate_offsets.ps1` as a pre-build step and writes `src/config/GeneratedOffsets.h` from the dump. The build stops if the dump is missing or offsets cannot be resolved.

`loader.vcxproj` depends on `tools/packer`. It packs `build/x64/Release/lavender.dll` into `src/loader/payload.bin` (XPRESS-Huffman compression plus a stream cipher) and compiles that file into `loader.exe` as a resource.

Output:

- `build/x64/Release/lavender.dll` - the module itself.
- `build/x64/Release/loader.exe` - the shippable single-file loader with the DLL embedded.

## Usage

- Run `build/x64/Release/loader.exe`. The DLL expects the loader handshake and refuses to initialize otherwise.
- Enter your license key and press Sign in.
- Press Inject. The loader takes care of Steam, CS2, waiting for the game and mapping the module.
- Press INSERT to open the menu. The key can be changed in the Config tab.
- Close CS2 to remove the cheat from the game.

To ship it to someone else, give them only `loader.exe`. The `lavender_loader.ini` next to it holds the remembered key and should not be shared.

## Configuration

- Configs: `%USERPROFILE%\Documents\lavender\configs\<name>.lav`
- Grenade helper spots: `%USERPROFILE%\Documents\lavender\nadeHelper\<map>.txt`
- Loader settings (remembered key, console toggle): `lavender_loader.ini` next to `loader.exe`

The grenade helper starts with no spots. The old built-in list was removed because it was outdated and did not match the current maps.

## Logs

- `%TEMP%\lavender.log` - full log, only written when the `LAVENDER_LOG` environment variable is set (for example `set LAVENDER_LOG=1` before launching). Off by default because some features are chatty.
- `%TEMP%\lavender_crash.log` - written on an unhandled crash, with the last recorded actions leading up to the fault.

## Notes

- Offsets are tied to the CS2 build the dump was taken from. Re-dump after a game update and rebuild.
- Movement helpers are best-effort; some (such as bunny hop) are not fully reliable.
- The loader uses a compact auth client for license checks and a periodic heartbeat.

## Repository layout

```
src/
  dllmain.cpp        DLL entry, handshake check, initialization, hooks
  config/            generated offsets and offset config
  loader/            loader UI, auth client, manual mapper, payload embed
  core/
    config/          config save and load
    cvar/            console variable access
    diagnostics/     logging, perf counters, crash beat ring
    features/
      combat/        legit aim, triggerbot, spread, penetration, accuracy,
                     weapon state, lag compensation
      movement/      doli movement suite and movement extras
      skins/         weapon, knife, glove and agent catalogs + application
      visuals/       chams, glow, esp, backtrack, removals, skybox, world,
                     effects, particles, radar, spotify, third person,
                     bomb timer, grenade and grenade helper
    hooks/           Present, CreateMove, sort, inline and vmt hooks
    input/           input helper
    interfaces/      interface manager
    memory/          pattern scanning and offset manager
    steam/           steam user access
    systems/         entities, bones, hitboxes, local, prediction, tracing,
                     schemas, game events, view
  render/            menu, widgets, style, blur
  sdk/               entity definitions
ThirdParty/          ImGui and fonts
tools/               offset generator and payload packer
a2x/                 cs2-dumper and its output
build/               build output
```

## License

MIT. See [LICENSE](LICENSE).

Not affiliated with Valve. Use at your own risk.