"""Check the farm's save continuation; optionally compare a native control (bench output dirs)."""

import hashlib
import json
import math
import sys
import zipfile
from pathlib import Path


def events(run, kind):
    rows = map(json.loads, (run / "events.jsonl").read_text().splitlines())
    return [row for row in rows if row["kind"] == kind]


def checkpoint(run):
    with zipfile.ZipFile(run / "session-district-end.sav") as archive:
        entry, = [p for p in archive.namelist() if p.endswith("/resident-district")]
        return archive.read(entry)


def compare(live, reload, native=None):
    key = "BAU_904_BAUER#1000"
    residents = [e for e in events(live, "resident") if e["key"] == key]
    replay = [e for e in events(reload, "resident") if e["key"] == key]
    initial, meeting, after, arrival = residents
    assert meeting["depart"] == 82820 < meeting["now"] < meeting["arrive"] == 83541
    assert all(e["native_npcs"] == 1053 for e in residents)
    assert [(e["residents"], e["tested_groups"]) for e in events(live, "resident_interest")] == [
        (0, 0), (0, 0), (2001, 1)
    ]
    for left, right in zip((meeting, after, arrival), replay, strict=True):
        for field in ("world_ms", "id", "state", "edge_from", "edge_to", "position", "feet",
                      "depart", "arrive", "began", "ends", "routine_place", "waiting"):
            assert left[field] == right[field], field
    image = checkpoint(live)
    assert image == checkpoint(reload), "district diverged after load"
    print("Save continuation:", len(image), "bytes,", hashlib.sha256(image).hexdigest())
    if native is None:
        return
    witness, = events(native, "resident_witness")
    if (witness["key"], witness["start"]) != (key, initial["from"]):
        raise ValueError(f"Native startup identity or waypoint mismatch: {witness}")
    print(f"Native witness: {key}, slot {witness['slot']}, {witness['start']}")
    samples = events(native, "npc_character_place_probe")
    if len(samples) != 3:
        raise ValueError(f"Incomplete native control: {len(samples)} of 3 observations")
    for resident, sample in zip((meeting, after, arrival), samples, strict=True):
        assert resident["t"] == sample["t"], "different simulation steps"
        body = sample["owner"]
        print(f"{sample['label']}: {math.dist(resident['feet'], body['position_cm']):.2f} cm, "
              f"district {resident['state']} at {resident['edge_to']}; "
              f"native {body['state']} stage {body['activity_stage']} at {body['current_waypoint']}")


if __name__ == "__main__":
    compare(*(Path(arg) for arg in sys.argv[1:]))
