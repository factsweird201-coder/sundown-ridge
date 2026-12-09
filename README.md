# Sundown Ridge

An original open-world Western for Windows, written from scratch in C++ on **DirectX 12**.
The terrain, town layout, wildlife, music and sound effects are generated in code when the game starts. People are realistic, rigged MakeHuman characters, horses are a detailed rigged model with real animation clips, and buildings wear photoscanned wood, stone and tin. All three are converted from open assets into `build/data/` (see [Credits](CREDITS.md)).

### ▶ [Play it in your browser](https://factsweird201-coder.github.io/sundown-ridge/)

No install: the same game runs on any laptop with a WebGPU browser (latest Chrome or Edge on Windows, Mac or ChromeOS, or Safari 26). It downloads about 60 MB the first time.

![Mirror Lake Overlook](screenshots/06_vista_mirror_lake.jpg)

![Characters](screenshots/09_characters.jpg)

![Main street](screenshots/13_main_street.jpg)

![Photoscanned wood](screenshots/16_scanned_wood.jpg)

![Gunfight on horseback](screenshots/15_rider_gunfight.jpg)

![Juniper](screenshots/17_juniper.jpg)

![Wild horses](screenshots/18_wild_horses.jpg)

## The frontier

- **About 16 km² to roam**, built procedurally each launch (seed 1234, so everyone gets the same map):
  - the jagged Sawtooth Peaks to the north, aspen foothills to the west, and red terraced badlands to the south
  - a winding river feeding Mirror Lake
  - wagon roads, about 12,600 trees, rock outcrops and wildflower meadows
- **Harlow's Rest**, a frontier town with:
  - a hotel, general store, gunsmith, saloon, bank, sheriff's office, livery, church, water tower and a turning windmill
  - townsfolk who wander, greet you and wave
- **5 outlaw camps** (Rattler's Den, Cutthroat Ridge, Buzzard Rock, Widow's Bluff, Dry Creek Camp):
  - outlaws patrol and sit around campfires
  - they spot you (crouch to sneak), then flank, take cover positions, shoot and reload
  - cleared camps pay out their stash and respawn after a day and a half of game time
- **Bounties**: five named outlaws are posted on the sheriff's board. Accept one, track them to their camp, put them down, then collect the reward.
- **Road ambushes** happen when you ride the roads far from town.
- **Wildlife**: deer, elk, bison herds, wild horses, circling eagles, and wolf packs that hunt you at night.
  - Skin what you hunt and sell the pelts at the store.
- **Your horse, Juniper**, a paint horse with a fitted saddle and bridle:
  - Whistle for her with H.
  - Her walk, gallop, idles, grazing, sliding stop and fall are real animation clips, played in step with her speed.
  - Gaits run from walk to trot, canter and gallop. Gallop drains her stamina.
  - She rears if you gallop into a wall.
  - A cinematic camera can auto-ride you to your map waypoint.
- **Gunplay**:
  - Cattleman revolver, plus a lever-action rifle you can buy.
  - Head, body and limb hit zones; reloading; recoil.
  - **Steady Hand** slows time while you aim.
- **Economy**:
  - Store: ammunition, health tonics, horse revivers, the rifle, a long-barrel upgrade and a permanent Steady Hand upgrade.
  - Saloon: whiskey and a hot meal.
  - Hotel: sleep until morning or evening, which also saves the game.
- **12 scenic vistas** on high ground, each marked with a cairn and flag. Finding one plays a cinematic reveal and pays $10.
- **Day/night cycle and weather**:
  - A full day lasts 48 minutes.
  - Weather moves between clear skies, cloud and rain with thunder.
  - Nights are moonlit and starry, with glowing lamps, windows and campfires, and fireflies.
- **Photo mode**: free camera, time-of-day scrubbing, five film looks, letterbox and screenshots.

## Rendering

- Physically based sky with a per-frame sky-view LUT, sun and moon, stars and a Milky Way, and a drifting cloud layer that casts shadows
- Three cascades of soft sun shadows
- Planar water reflections, so the lake mirrors the mountains
- Water made of analytic directional waves with drifting calm and rough patches, fine ripples and shore foam. Waves too small for a pixel fade out and turn into glint roughness, so the sun's reflection becomes a soft sheen in the distance instead of sparkling.
- Anti-shimmer: mipmapped, anisotropic noise for all surface detail, plus band-limited cliff strata, road ruts and plank seams. Distant grass thins and widens so it stops flickering.
- Quadtree terrain with detail normals, cliff strata, snowlines and wagon ruts
- GPU grass and wildflowers. Wind gusts roll across the meadows as travelling waves (shared with tree sway), every blade flutters on its own phase and bends along an arc, and the grass brightens where a gust passes.
- Instanced foliage with level-of-detail cross-fade
- Realistic people: five rigged MakeHuman characters with skin, eye, hair and clothing textures, GPU-skinned with a 53-bone skeleton.
  - They are driven by the game's own procedural animation: walking, riding, aiming, sitting, waving and dying. Fingers curl around reins and guns.
  - Shirts, trousers, boots and hair are re-dyed per character, so a crowd doesn't look cloned.
  - Hats, gun belts, holsters and guns are fitted to each body.
  - Beyond 90 m they swap to the lighter procedural figures.
- Photoscanned building materials (7 Poly Haven sets in a texture array) with normal maps, roughness and AO. Paint tinted per building flakes off to bare boards, and grime, drips and rust are layered on top.
- Physically based shading for people, gear and buildings: GGX specular with sky reflections, skin with subsurface-style wrap lighting, pores, stubble and drawn-in eyebrows; hair and beards lit along the strands with wispy edges; felt hats, leather, plaid flannel, wool, denim, waxed canvas and sheepskin
- Buildings made from a building kit: weathered clapboard with peeling paint, board-and-batten barns, round-log cabins with chinking, cased sash windows with real glass, panelled doors, shingle and rusting tin roofs, stone footings, bracketed false fronts with painted sign lettering
- Particles: campfire flames, embers and smoke, hoof dust, muzzle flashes, tracers, rain and fireflies
- Point lights for lamps, campfires and muzzle flashes
- Light shafts, bloom, ACES tone mapping, warm cinematic grading, vignette and film grain, FXAA

Measured speed: about 55–60 fps at 1600×900 under GameBridge (Wine + D3DMetal) on an M2 MacBook Air. Native Windows with a DirectX 12 GPU should be faster.

## Controls

| Keyboard / mouse | Action | Gamepad |
|---|---|---|
| W A S D | Move / steer horse | Left stick |
| Mouse | Look | Right stick |
| Shift | Sprint; on horseback tap to spur (gallop) | A |
| Space | Jump | X |
| C | Crouch / sneak | B |
| E | Interact, mount, dismount, loot, skin, shop | Y |
| H | Whistle for your horse | RB |
| Q (hold, or tap to lock) or right mouse | Aim | LT |
| Left mouse | Shoot | RT |
| R | Reload | X |
| 1 / 2 / wheel | Revolver / rifle | D-pad left/right |
| F (while aiming) | Steady Hand (slow time) | LB |
| T | Drink a health tonic | D-pad up |
| V (mounted) | Cinematic camera / auto-ride to waypoint | |
| M | Map (click to set a waypoint, drag to pan, wheel to zoom) | Back |
| P | Photo mode | |
| F5 | Quick save | |
| F12 | Screenshot | |
| Esc | Pause menu (settings, controls, save, quit) | Start |
| Alt + Enter | Fullscreen | |

## Building

It cross-compiles from macOS (or Linux) using MinGW-w64:

```bash
brew install mingw-w64
./build.sh            # -> build/SundownRidge.exe
./build.sh scenetest  # -> build/scenetest.exe (scenery-only camera harness)
```

`build.sh` embeds the HLSL from `shaders/` into the executable. Shaders are compiled at startup with `d3dcompiler_47.dll`, which ships with Windows 10 and 11.

### Rebuilding the asset data

You only need this if you change the characters or materials. The files in `build/data` are already built. Rebuilding needs [Blender](https://www.blender.org) 4.5 with the MPFB 2 extension. Install the MakeHuman asset packs with `tools/mpfb_install_packs.py`.

```bash
B=~/Applications/Blender.app/Contents/MacOS/Blender
$B -b --factory-startup -P tools/convert_textures.py -- third_party/polyhaven build/data/buildings.tex
$B -b -P tools/make_humans.py -- build/data/chars            # all five, or name some: drifter outlaw
$B -b --factory-startup -P tools/make_horse.py -- build/data/chars   # horse.chr from third_party/horse
```

`tools/make_humans.py` defines the five characters (drifter, townsman, elder, rancher, outlaw): body shape, age, skin, hair, eyes and clothes. It exports each one as a `.chr` file containing the skinned mesh, the skeleton (arms posed hanging, to match the game's rest pose) and mipmapped textures.

`tools/make_horse.py` reads the horse glTF in `third_party/horse` (download it from the Sketchfab page in the credits) and writes `horse.chr` version 2. Besides the mesh and textures, this holds 20 baked animation clips, as per-frame skinning transforms at 30 fps, and named markers: the saddle seat, horn, bit rings, stirrups and body points. It also builds a second, solid coat by recolouring the white paint patches, so wild horses can be dyed any colour.

## Running

- **Windows 10/11**: copy `build/SundownRidge.exe` together with the `build/data` folder and run it. You need a DirectX 12 GPU. Without `data/`, the game still runs with procedural people and buildings.
- **Mac via GameBridge**:

  ```bash
  ~/.local/bin/gamebridge run "$PWD/build/SundownRidge.exe"
  ```

These files are written next to the executable:

- `save.txt`: your saved game (written by the hotel, campfire rests, F5 and quitting)
- `settings.txt`: graphics, audio and input options
- `Screenshots/`: F12 and photo-mode pictures (BMP)
- `SundownRidge.log`: startup and performance log

`SundownRidge.exe --models` poses people, the saddled horse and the wildlife in the main street and photographs them up close. It adds two street views, two close-ups of the buildings and three horse scenes: 18 shots, about a minute.

`--models-from N` starts the showcase at scene N: 11 and 12 are the street views, 13 and 14 are close-ups of a wall and the cabin, 15 is a band of wild horses (grazing, walking, galloping), 16 is Juniper walking and 17 shows the fall. `--skin-debug 1` skips skinned shadows and reflections, and `--skin-debug 2` hides the realistic bodies. Both are for profiling.

Add `--max` to start with the window maximised. Every 10 seconds the log records CPU time per stage, and on native Windows GPU time per render pass. Timestamp queries return zero under D3DMetal.

`SundownRidge.exe --tour` runs an automated tour that drives the game through town, riding, a camp gunfight, wildlife, the map, the store, a vista and night. It saves a screenshot at each stop and then quits. It is useful for testing.

## Source layout

| File | What it does |
|---|---|
| `src/Gfx.*` | D3D12 device, swap chain, descriptor heaps, upload ring, pipelines |
| `src/Renderer.*` | All render passes: sky, shadows, reflections, terrain, meshes, grass, water, particles, post-processing, UI |
| `src/Environment.cpp` | Sun and moon, time of day, weather, exposure |
| `src/World*.cpp` | Terrain, river, roads, biomes, town, camps, vistas, vegetation, parchment map, collision |
| `src/Skinned.cpp` | Loads the `.chr` characters and horse, blends baked clips, and draws them with GPU skinning (palettes in a typed buffer, t13) |
| `tools/*.py` | Blender scripts that build `build/data` from the Poly Haven, MakeHuman and Sketchfab horse assets |
| `src/Characters.*` | Procedurally modelled and animated people, horses, deer, elk, bison, wolves and birds. Every part is a smooth lofted or sculpted mesh: faces with eyes, brows, lips, hair and beards; dusters with swinging tails; cowboy, bowler and flat hats; revolver, rifle, holster and gun belt; saddle with striped blanket, bedroll and saddlebags; bridle and reins. |
| `src/Game.cpp` | Player, horse, camera, gunplay, interactions, shops, save/load, photo mode, title |
| `src/GameWorld.cpp` | Outlaw AI, townsfolk, wildlife AI and spawning, particles, ambience, actor drawing |
| `src/GameHud.cpp` | HUD (minimap, cores, compass), map, menus, shop, title, loading, photo-mode overlay |
| `src/Audio.*` | XAudio2 with all sounds synthesised: gunshots with echoes, hooves, wolves, guitar score |
| `src/Ui.*` | GDI-rasterised font atlas and 2D drawing |
| `shaders/*.hlsl` | Sky, terrain, mesh, grass, water, particles, post-processing, UI |

## Browser version

`tools/web/` builds the same C++ game for the web (WebAssembly + WebGPU):

- `build_shaders.py` converts the HLSL shaders to WGSL (DXC under Wine → SPIR-V → naga). The result is checked in as `web/gen/shaders.js`.
- `shrink_data.py` makes a smaller copy of `build/data` (512 px textures) for the download.
- `build_web.sh` compiles with Emscripten into `web/dist/`.

The renderer is unchanged: `src/web/d3d_shim.h` gives it a Direct3D 12-shaped command list, and `web/gfx.js` replays each frame with WebGPU. Platform, audio and fonts have browser versions in `src/web/` and `web/platform.js`.
