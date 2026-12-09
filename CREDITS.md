# Credits

Sundown Ridge's code, terrain, town layout, sounds and music are original and generated in code. The realistic people, the horse and the photoscanned building surfaces come from the open assets below. They are converted into `build/data/` by the scripts in `tools/`.

## Photoscanned materials ([Poly Haven](https://polyhaven.com), CC0)

| Material | Used for |
|---|---|
| distressed_painted_planks | painted clapboard siding |
| old_planks_02 | porch decks |
| weathered_planks | bare boards and peeled paint |
| roof_09 | roof shingles (greyed) |
| corrugated_iron | tin roofs |
| rustic_stone_wall | stone footings and chimneys |
| rough_wood | trim, posts, logs and signs |

## People ([MakeHuman](http://www.makehumancommunity.org) via [MPFB 2](https://static.makehumancommunity.org/mpfb.html))

The base body, the `game_engine` skeleton, the skins, eyes, eyebrows, eyelashes and hair (`short01`–`short04`) are from the MakeHuman system assets and community skin packs. These are CC0.

These clothing assets are **CC BY**, and the attribution below is required:

| Asset | Author | Licence |
|---|---|---|
| elvs_male_shirt_untucked_bd1 | Elvaerwyn | CC BY |
| elvs_male_shirt_tie_tucked1 | Elvaerwyn | CC BY |
| elvs_male_trouser | Elvaerwyn | CC BY |
| mindfront_male_trousers_1, mindfront_male_trousers_2 | Mindfront (Sweden) | CC BY 4.0 |
| mindfront_shoes_biker_boots_male | Mindfront (Sweden) | CC BY 4.0 |
| punkduck_male_classic_jeans | punkduck | CC BY 4.0 |
| punkduck_riding_boots, punkduck_medieval_boots | punkduck | CC BY 4.0 |

Some boots in the MakeHuman packs are licensed AGPL3, for example `maciekg_leather_boots` and `scailman_low-heeled_boots`. They are deliberately not used.

## Horse

This work is based on ["Horse"](https://sketchfab.com/3d-models/horse-a6f860e43e364619bccb174a1ac7d0c9) by [henrysteve973](https://sketchfab.com/henrysteve973), licensed under [CC BY 4.0](http://creativecommons.org/licenses/by/4.0/).

It is used for Juniper and the wild horses: the mesh, saddle, bridle, mane, textures and animation clips. Changes made by `tools/make_horse.py`:

- converted to the game's format and coordinate system
- clips resampled to 30 fps
- textures resized
- a solid-coat texture variant derived from the paint coat
- mane coverage derived from its strand texture
