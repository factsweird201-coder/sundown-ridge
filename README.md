# Sundown Ridge

**A story-driven open-world Western, built from scratch in C++ on its own DirectX 12 engine.**

Winter, 1887. You're Eli Calder, an express guard left for dead in a blizzard on the Sawtooth Pass after the Vane gang hits your stagecoach. A trapper digs you out of the snow. When you can ride again, you go after them, down through mountain camps and frontier towns, toward a reckoning at Dry Creek.

The terrain, towns, wildlife, music and sound effects are all generated in code when the game starts. People are rigged, realistic characters. Horses use a detailed rigged model with real animation clips. Buildings are finished in photoscanned wood, stone and tin.

### ▶ [Play it in your browser](https://factsweird201-coder.github.io/sundown-ridge/)

No install needed. It runs on any laptop with a WebGPU browser (latest Chrome or Edge on Windows, Mac or ChromeOS, or Safari 26) and downloads about 55 MB the first time.

![Mirror Lake Overlook](screenshots/06_vista_mirror_lake.jpg)

![Main street](screenshots/13_main_street.jpg)

![Gunfight on horseback](screenshots/15_rider_gunfight.jpg)

![Characters](screenshots/09_characters.jpg)

![Juniper](screenshots/17_juniper.jpg)

![Wild horses](screenshots/18_wild_horses.jpg)

## Story mode

Ten chapters, told through cinematic cutscenes and conversations with named characters:

| | Chapter |
|---|---|
| I | **Whiteout**: the stagecoach robbery, the blizzard, and waking up in Mose Tanner's cabin |
| II | **A Stranger in Harlow's Rest**: Sheriff Cole and the bounty on Silas Vane |
| III | **Smoke at Calloway Farm** |
| IV | **The Gunsmith's Bargain** |
| V | **Rattler's Den** |
| VI | **Fires on the Horizon** |
| VII | **Sundown at Dry Creek** |
| VIII | **The Express Box**: after the stolen silver, from the assayer in Copper Gulch to Cutter Haines at Buzzard Rock |
| IX | **Ruthie**: Hollis's watch, and his widow in Elk Pass |
| X | **Spring Thaw** |

The world changes with the story: the snow of the prologue gives way to the spring melt by the end.

## The frontier

- **About 46 km² to roam** (6.8 × 6.8 km), with mountain ranges at the edge you can still climb. It's generated from a fixed seed, so everyone gets the same map:
  - the Sawtooth Peaks and, beyond them, the glaciers of the High Sawtooth
  - the forested Bitterroots to the west, aspen foothills, prairie and red terraced badlands
  - Thunder Canyon, a deep, terraced gorge winding out of the south-east
  - a river feeding Mirror Lake, and the high road that climbs over the Sawtooth saddle
  - anything short of a cliff can be climbed, but steep ground is a slow, tiring scramble
- **Seven towns**, each with its own store, saloon, hotel, livery, sheriff and bounty board:

  | Town | Character |
  |---|---|
  | **Harlow's Rest** | The county seat: hotel, general store, gunsmith, saloon, bank, sheriff's office, church, water tower and windmill |
  | **Elk Pass** | A timber town in the foothills: a steam sawmill with log decks and seasoning lumber at the foot of the street, a church at its head |
  | **Copper Gulch** | A dusty mining camp under red cliffs: a timber headframe over the shaft, ore carts, an ore bin loading the wagons, tailings, miners' tents |
  | **Riverbend** | Farm country out west: a tin-clad grain elevator by the road in, and a cable-ferry landing on the river |
  | **Whitepine** | A snowbound silver camp of log cabins at the top of the high road, with its own small mine |
  | **Sweetwater** | Cattle money on a wide drive street: painted houses, a bank, a white church and a stockyard with a loading chute |
  | **Bitter Springs** | Adobe round a plaza deep in the southern badlands: cantina, trading post, a mission with a bell gable |

  Each town has its own street width, layout and paint, and its townsfolk gossip about their own trade.
- **Every building can be entered**: saloons, stores, sheriff's offices with jail cells, banks, hotels, churches, barns, cabins and houses (the adobe homes of Bitter Springs and the landmarks are scenery).
- **Stagecoach travel** between towns from any livery, priced by distance. Your horse follows behind.
- **10 homesteads and ranches** along the roads, and **20 scenic vistas** on high ground. Finding a vista plays a cinematic reveal and pays a reward.

## Life on the frontier

- **Talk to anyone.** Greet, chat or antagonize townsfolk. They pass the time of day with each other, give directions to sights worth seeing, and recognise your face if there's a price on your head.
- **The law only counts what it sees.**
  - A crime matters only if someone witnesses it. A witness runs for the sheriff, and you can stop them or stare them down before they get there.
  - Once you're wanted, lawmen ride in and search a red circle around where you were last seen. Leave it and stay out of sight to slip away.
  - The bounty sticks to your name until you pay it at a sheriff's office or bounty board.
- **Bounty hunters** come after you while you carry a bounty. They're not lawmen, so shooting them won't make things worse with the law.
- **Hold-ups.** Aim at someone and press Z to rob them, if you're willing to live with the consequences.
- **Random encounters on the roads:**
  - a robbery in progress you can break up
  - a snakebit traveller who needs a health tonic
  - road ambushes far from town
- **9 outlaw camps**: Rattler's Den, Cutthroat Ridge, Buzzard Rock, Widow's Bluff, Dry Creek Camp, Black Pine Hollow, Hangman's Gulch, Coyote Flats and Skull Rock.
  - Outlaws patrol and sit around campfires.
  - They spot you (crouch to sneak), then flank, take cover, shoot and reload.
  - A cleared camp pays out its stash, and the camp fills up again after a day and a half of game time.
- **9 bounties** on named outlaws, from horse thief Hattie Crowe ($45) to Tobias "Two-Gun" Reed, wanted in three territories ($120). Accept one at the board, track them down and collect the reward.
- **Wildlife**: deer, elk, bison herds, wild horses, circling eagles, and wolf packs that hunt you at night. Skin what you hunt and sell the pelts.

## Your horse, Juniper

- A paint horse with a fitted saddle and bridle. Whistle for her with **H**.
- **Bond**: brush, pat and ride her to raise your bond through four levels. Each level gives her more stamina and faster recovery.
- Gaits run from walk to trot, canter and gallop, all real animation clips played in step with her speed. Galloping drains her stamina.
- She grazes, makes sliding stops and rears if you gallop into a wall.
- A cinematic camera can auto-ride you to your map waypoint.

## Gunplay and economy

- Cattleman revolver, plus a lever-action rifle you can buy.
- Head, body and limb hit zones, reloading, recoil and light aim assist.
- **Steady Hand** slows time while you aim.
- **Stores** sell ammunition, health tonics, horse revivers, the rifle, a long-barrel revolver and a permanent Steady Hand upgrade.
- **Saloons** serve whiskey and a hot meal.
- **Hotels** let you sleep until morning or evening.
- **Saving**: the game autosaves, and loading puts you back where you were. If you die, you respawn near where you fell.

## Day, night and weather

- A full day lasts 48 minutes.
- Weather moves between clear skies, cloud, and rain with thunder.
- Nights are moonlit and starry, with glowing lamps, windows and campfires, and fireflies.
- **Photo mode**: free camera, time-of-day scrubbing, five film looks, letterbox and screenshots.

## Rendering

- A physically based sky with a per-frame sky-view LUT, sun and moon, stars and the Milky Way. Cumulus clouds drift across it and cast shadows.
- Three cascades of soft sun shadows
- Planar water reflections, so the lake mirrors the mountains
- Water made of analytic directional waves, with drifting calm and rough patches, fine ripples and shore foam
- Quadtree terrain with detail normals, cliff strata, snowlines and wagon ruts
- Anti-shimmer: mipmapped, anisotropic noise for all surface detail, and band-limited cliff strata, road ruts and plank seams
- GPU grass and wildflowers. Wind gusts roll across the meadows as travelling waves, which the trees share.
- Instanced foliage (pines, aspens, oaks) with level-of-detail cross-fade
- Realistic people built from rigged MakeHuman characters, GPU-skinned with a 53-bone skeleton:
  - They are driven by the game's own procedural animation: walking, riding, aiming, sitting, lying, waving and dying.
  - Faces are rugged, with stubble and beards. Period clothing has woven fabrics and tailored coats with stitched edges and horn buttons.
  - Clothes and hair are re-dyed per character, so a crowd doesn't look cloned.
- Photoscanned building materials, with paint that flakes off to bare boards and layered grime, drips and rust
- Physically based shading for skin, hair, felt, leather, wool, denim, canvas and sheepskin
- Particles: campfire flames, embers and smoke, hoof dust, muzzle flashes, tracers, rain and fireflies
- Point lights for lamps, campfires and muzzle flashes
- Light shafts, bloom, ACES tone mapping, cinematic grading, vignette, film grain and anti-aliasing

The browser version runs at a steady 144 fps with about 175 people in the world, on a laptop with a recent GPU.

## Controls

| Keyboard / mouse | Action |
|---|---|
| W A S D | Move / steer horse |
| Mouse | Look |
| Shift | Sprint; on horseback, tap to spur (gallop) |
| Space | Jump |
| C | Crouch / sneak |
| E | Interact, mount, dismount, loot, skin, shop |
| G | Greet, chat, defuse |
| X | Antagonize |
| H | Whistle for your horse |
| B | Brush or pat your horse |
| Q (hold, or tap to lock) or right mouse | Aim |
| Left mouse | Shoot |
| Z (while aiming at someone) | Hold up / rob |
| R | Reload |
| 1 / 2 / wheel | Revolver / rifle |
| F (while aiming) | Steady Hand (slow time) |
| T | Drink a health tonic |
| V (mounted) | Cinematic camera / auto-ride to waypoint |
| M | Map (click to set a waypoint, drag to pan, wheel to zoom) |
| P | Photo mode |
| F5 | Quick save |
| F12 | Screenshot |
| Esc | Pause menu (settings, controls, save, quit) |
| Alt + Enter | Fullscreen |

Gamepads (XInput) are fully supported.

## Building

It cross-compiles from macOS (or Linux) using MinGW-w64:

```bash
brew install mingw-w64
./build.sh            # -> build/SundownRidge.exe
./build.sh scenetest  # -> build/scenetest.exe (scenery-only camera harness)
```

`build.sh` embeds the HLSL from `shaders/` into the executable. Shaders are compiled at startup with `d3dcompiler_47.dll`, which ships with Windows 10 and 11.

### Rebuilding the asset data

You only need this if you change the characters or materials. Rebuilding needs [Blender](https://www.blender.org) 4.5 with the MPFB 2 extension. Install the MakeHuman asset packs with `tools/mpfb_install_packs.py`.

```bash
B=~/Applications/Blender.app/Contents/MacOS/Blender
$B -b --factory-startup -P tools/convert_textures.py -- third_party/polyhaven build/data/buildings.tex
$B -b -P tools/make_humans.py -- build/data/chars            # all five, or name some: drifter outlaw
$B -b --factory-startup -P tools/make_horse.py -- build/data/chars   # horse.chr from third_party/horse
```

`tools/make_humans.py` defines the base characters (drifter, townsman, elder, rancher, outlaw): body shape, age, skin, hair, eyes and clothes. It exports each one as a `.chr` file containing the skinned mesh, the skeleton and mipmapped textures.

`tools/make_horse.py` reads the horse glTF in `third_party/horse` (download it from the Sketchfab page in the credits) and writes `horse.chr`. Besides the mesh and textures, this holds 20 baked animation clips and named markers for the saddle, stirrups and bridle. It also builds a solid-coat variant, so wild horses can be dyed any colour.

## Running

- **Windows 10/11**: copy `build/SundownRidge.exe` together with the `build/data` folder and run it. You need a DirectX 12 GPU.
- **Mac via GameBridge**:

  ```bash
  ~/.local/bin/gamebridge run "$PWD/build/SundownRidge.exe"
  ```

These files are written next to the executable:

- `save.txt`: your saved game
- `settings.txt`: graphics, audio and input options
- `Screenshots/`: F12 and photo-mode pictures
- `SundownRidge.log`: startup and performance log

### Testing options

| Option (desktop) | Browser | What it does |
|---|---|---|
| `--tour` | `?tour` | Automated tour through every system: riding, a camp gunfight, wildlife, the map, shops, interiors, the law, all the towns, encounters, the stagecoach and aerial views. Saves a screenshot at each stop. |
| `--models` | `?models` | Poses people, horses and wildlife in the main street and photographs them up close |
| `--towns` | | Photographs each small town's landmark from the street and from the air (the mine, the sawmill, the grain elevator and ferry landing, the stockyard, the adobe plaza) |
| `--max` | | Starts with the window maximised |

## Source layout

| File | What it does |
|---|---|
| `src/Gfx.*` | D3D12 device, swap chain, descriptor heaps, upload ring, pipelines |
| `src/Renderer.*` | All render passes: sky, shadows, reflections, terrain, meshes, grass, water, particles, post-processing, UI |
| `src/Environment.cpp` | Sun and moon, time of day, weather, exposure |
| `src/World.*`, `src/WorldGen.cpp` | Terrain, mountain ranges, rivers, roads, biomes, towns, camps, homesteads, vistas, collision |
| `src/WorldMeshes.cpp` | The building kit and props |
| `src/Interiors.*` | Walk-in interiors for every building type |
| `src/Story.cpp`, `src/Cutscene.cpp` | The ten-chapter story, objectives and cinematic scenes |
| `src/Talk.cpp` | Conversations with townsfolk |
| `src/Law.cpp` | Witnesses, wanted status, lawmen, bounties |
| `src/Encounters.cpp` | Road encounters, bounty hunters, the stagecoach, horse bond |
| `src/Characters.*` | Procedurally modelled and animated people, horses, wildlife, clothing, weapons and tack |
| `src/Skinned.cpp` | Loads the rigged characters and horse, blends baked clips, and draws them with GPU skinning |
| `src/Game.cpp` | Player, horse, camera, gunplay, interactions, shops, save/load, photo mode |
| `src/GameWorld.cpp` | Outlaw AI, townsfolk, wildlife AI and spawning, particles, ambience |
| `src/GameHud.cpp` | HUD, map, menus, shops, title, loading, photo-mode overlay |
| `src/Audio.*` | XAudio2 with all sounds synthesised: gunshots with echoes, hooves, wolves, guitar score |
| `src/Ui.*` | Font atlas and 2D drawing |
| `shaders/*.hlsl` | Sky, clouds, terrain, mesh, skin, grass, water, particles, post-processing, UI |
| `tools/*.py` | Blender scripts that build `build/data` from the open assets |

## Browser version

`tools/web/` builds the same C++ game for the web (WebAssembly + WebGPU):

- `build_shaders.py` converts the HLSL shaders to WGSL (DXC → SPIR-V → naga). The result is checked in as `web/gen/shaders.js`.
- `shrink_data.py` makes a smaller copy of `build/data` for the download.
- `build_web.sh` compiles with Emscripten into `web/dist/`.

The renderer is unchanged: `src/web/d3d_shim.h` gives it a Direct3D 12-shaped command list, and `web/gfx.js` replays each frame with WebGPU.

## Credits

The code, terrain, towns, story, sounds and music are original. The realistic people, the horse and the photoscanned building surfaces come from open assets (Poly Haven, MakeHuman and a CC BY horse model). See [CREDITS.md](CREDITS.md) for the full list and required attributions.
