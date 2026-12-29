# Census of the geometry of the world

The scripts that remove numbers [note-book](../README.md#1-the-standard-and-our-world-in-numbers). Just reading the database; the results are written to the current folder, so run from the working folder outside the repository. Needed `numpy`. The base is taken from `JIVAT_BASE` or the latest in the `~/.cache/gothic-ai/base`.

```
python3 <repo>/reports/engine/2026-11-12-world-detail/census/load.py NEWWORLD      # piece -> NEWWORLD.npz
python3 <repo>/reports/engine/2026-11-12-world-detail/census/census.py NEWWORLD 1  # classes, density, slopes, layers on the grid 1 m
python3 <repo>/reports/engine/2026-11-12-world-detail/census/vobs.py NEWWORLD      # class-class
```

`classify.py` — rules of class of materials by name; this is an approximation, check the 40 table of the largest materials in the report. On Mac, the entire run of `NEWWORLD` takes less than a minute on a single core.

These scripts were replaced by the [`scripts/content/world/world_census.py`](../../../../scripts/content/world/world_census.py) tool (1 [landscape-plan](../../../../docs/landscape-plan.md) step): the same definitions by single command, by area and with content; scripts remain a study record.
