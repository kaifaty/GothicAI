# Cloth inventory

The utility reads the full-time VDF through ZenKit. Game and render not running.
Visual names, vob flags, positions and materials are taken from the original
`NEWWORLD.ZEN`, `OLDWORLD.ZEN`, `ADDONWORLD.ZEN`, `DRAGONISLAND.ZEN`.
Archives are mounted with `VfsOverwriteBehavior::OLDER`, as in the engine
(`Resources::loadVdfs`): new resources are replacing old ones.

```sh
cmake -S scripts/cloth -B /tmp/gothic-cloth-census -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/gothic-cloth-census --target cloth-census --parallel 3
/tmp/gothic-cloth-census/cloth-census "$GAME_ROOT" > /tmp/cloth-vobs.csv
/tmp/gothic-cloth-census/cloth-census "$GAME_ROOT" --world-materials > /tmp/cloth-world-materials.csv
/tmp/gothic-cloth-census/cloth-census "$GAME_ROOT" OC_LOB_FLAG_SMALL.3DS ADD_PIRATEFLAG.MMS NW_MORPH_ORC_STANDART_01.MMS > /tmp/cloth-geometry.csv
/tmp/gothic-cloth-census/cloth-census "$GAME_ROOT" --texture OBJ_CITY_SIGNSALL_01.TGA > /tmp/cloth-signs.ppm
```

Without additional arguments, it is CSV everyone vob flat-eyed;
the total amount of vob of each world goes into stderr. `visual_type` use
significance ZenKit: 0 — decal, 1 — mesh, 2 — MRM, 3 — PFX, 5 — model,
6 — morph mesh. `anim_mode`: 0 — NONE, 1 — WIND, 2 — WIND_ALT.
Non-zero `anim_mode` at zero `anim_strength` does not involve swinging the mesh.

`--world-materials` outputs `worldmaterial` records with the name of the world, index,
name and texture of the material, `wave_mode`, amplitude and number of triangles.
For materials with the names of fabric, flags, sails and signs adds a record
`worldface` with reference indexes and triangle coordinates. It allows for that
distinguish between the independent vob and the tissue sewn into the level, and count the connected
islands. Additional visual names display MRM/MMB geometry and indexes,
which is driven by the original morph animation. `--texture` decodes the original
texture in PPM to test material.

The output with the original geometry and images is stored locally, in git
leave out. Census results and anchorage coordinates - in
`reports/physics/2026-10-18-cloth/validation-notes.md`.

`Jivat/data/cloth-vobs.csv` it contains four main fields without a title:
visual without expansion, fastening, hardness of 0–1, glob fabric material.
`x:min:1.5` it fixes the vertices in 1,5 cm from the minimum local X boundary;
`y:max:22` —  22 cm from the maximum Y boundary. The border is considered only
material-selected. The remaining mixed mix materials remain
hard-hitting. There are no rules on guesses from names: each rule is checked
baseline tops and materials.

Optional fifth field - capsule of own attachment:
`fromX:fromY:fromZ;toX:toY:toZ;radius`, local centimeters. She's holding
orced standard outside the measured rod without collision requests
world; fixed points remain fixed.

`Jivat/data/cloth-world.csv` it sets the material, geometry, fastening,
hardness, island filter and linear attenuation in 1/s. For the high chief
the ship's flag is used 0,5 / s, for the rest of the cloths - 1,5 / s:
excessive attenuation slows down the fall of a long canvas into hanging rest.
