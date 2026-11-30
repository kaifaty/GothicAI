"""Check the farm's save continuation; optionally compare a native control (bench output dirs)."""

import csv
import hashlib
import json
import math
import struct
import sys
import zipfile
from pathlib import Path


def events(run, kind):
    rows = map(json.loads, (run / "events.jsonl").read_text().splitlines())
    return [row for row in rows if row["kind"] == kind]


def checkpoint(run, mark="end"):
    with zipfile.ZipFile(run / f"session-district-{mark}.sav") as archive:
        entry, = [p for p in archive.namelist() if p.endswith("/resident-district")]
        return archive.read(entry)


def compare_arrival(run, control, baseline):
    start, before, after = events(run, "resident")
    assert all(r["key"] == "BAU_904_BAUER#1000" for r in (start, before, after))
    assert start["world_ms"] == 82943000
    assert before["world_ms"] == 83540879 and before["arrive"] == 83541 and not before["waiting"]
    assert after["world_ms"] == 83541357 and after["arrive"] == 0 and after["waiting"]
    assert after["from"] == before["to"] == "NW_BIGFARM_KITCHEN_09" and after["routine_place"] is None
    pulse, = events(run, "resident_district")
    assert pulse["last_due"] == after["now"] and pulse["t"] == after["t"]
    assert pulse["residents"] == 2001 and pulse["native_npcs"] == 1053
    assert pulse["queue_pops"] == 1841 and 0 < pulse["publish_ns"]
    # Direct core replay from the archived mid-route save, through the arrival second.
    wrapper = checkpoint(run, "arrival")
    assert struct.unpack_from("<I?", wrapper) == (3, True)
    offset = 9 + struct.unpack_from("<I", wrapper, 5)[0]
    size, = struct.unpack_from("<I", wrapper, offset)
    raw = wrapper[offset + 4:offset + 4 + size]
    digest = hashlib.sha256(raw).hexdigest()
    assert digest == "48a898d15cd0165e70b2685e9b3728aa4b2adc03305c119c8659d7f4e91b2232", digest
    assert checkpoint(run) == checkpoint(control), "end differs from the archived teacher run"
    print("Arrival snapshot:", digest, "; end identical to archive")
    print("Pops:", pulse["queue_pops"], "prepared:", pulse["prepared"],
          "main / worker batch / wait (ms):", *(round(pulse[k] / 1e6, 4)
          for k in ("publish_ns", "worker_batch_ns", "wait_ns")))
    old, = events(baseline, "resident_district")
    assert pulse["prepared"] and not old["prepared"] and old["last_due"] == pulse["last_due"]
    assert pulse["ready_at_due"] and pulse["wait_ns"] == 0 and pulse["publish_ns"] <= 250_000
    assert wrapper == checkpoint(baseline, "arrival")


def compare_shift(control, live):
    def district_at_shift(run):
        shift, = [e for e in events(run, "resident_district") if e["last_due"] == 82820]
        return shift

    old, new = map(district_at_shift, (control, live))
    for field in ("residents", "native_npcs", "routine_clocks", "queue_pops"):
        assert old[field] == new[field], field
    before, after = [e for e in events(live, "resident") if e["id"] == 1]
    assert before["key"] == after["key"] and (before["now"], after["now"]) == (82819, 82820)
    assert before["began"] < 82820 == after["began"] == after["depart"]
    assert before["state"] == "ZS_SAW"
    assert after["state"] == ("ZS_SMALLTALK" if new["routine_clocks"] == 2001 else "ZS_SIT_CHAIR")
    for a, b in zip(events(control, "resident_interest"), events(live, "resident_interest"), strict=True):
        for field in ("t", "nearest", "tested_groups", "residents"):
            assert a[field] == b[field], field
    for mark in ("mid", "end"):
        a, b = checkpoint(control, mark), checkpoint(live, mark)
        # The archive is a v2 district. v3 added a native binding after the Society checkpoint.
        assert struct.unpack_from("<I", a) == (2,) and struct.unpack_from("<I", b) == (3,)
        assert struct.unpack("<I?I", b[-9:]) == (0xffffffff, False, 0xffffffff)
        assert a[4:] == b[4:-9], f"{mark}: source or Society checkpoint differs"
        print(mark, "matches the synchronous district:", hashlib.sha256(a).hexdigest())
    print("Main thread (sync / prepared), worker (batch / whole job), wait, ms:",
          *(round(ns / 1e6, 4) for ns in (old["publish_ns"], new["publish_ns"],
            new["worker_batch_ns"], new["worker_ns"], new["wait_ns"])))
    for run, shift in ((control, old), (live, new)):
        with (run / "frameprofile.csv").open() as f:
            # Runner's frame clock starts at 1 ms; the scenario clock starts at 0.
            frame, = [r for r in csv.DictReader(f) if int(r["frame"]) == shift["t"] + 1]
        print(run.name, "complete headless step, ms:",
              round((int(frame["end_ns"]) - int(frame["begin_ns"])) / 1e6, 3))
    assert new["prepared"] and new["ready_at_due"] and new["wait_ns"] == 0
    assert 0 < new["worker_batch_ns"] <= new["worker_ns"] and 0 < new["publish_ns"] <= 250_000


def compare_body(live, reload):
    far, = events(live, "resident")
    born, saved, walking, end = events(live, "resident_body")
    loaded, resumed, resumed_end = events(reload, "resident_body")
    restored_id, = events(reload, "resident")
    assert restored_id["key"] == loaded["key"] and restored_id["feet"] == loaded["cm"]
    assert far["key"] == "BAU_904_BAUER#1000" and far["native_npcs"] == 1053
    assert far["depart"] < far["now"] < far["arrive"]
    for e in (born, saved, walking, end, loaded, resumed, resumed_end):
        assert e["key"] == far["key"] and e["native_npcs"] == 1054
    assert born["floor_cm"] is not None and abs(born["cm"][1] - born["floor_cm"]) < 2
    assert not born["collision"] and math.dist(born["cm"], far["feet"]) < 160
    assert born["state"] == "ZS_SIT_CHAIR"
    assert born["goal"] == far["edge_to"]
    # This edge heads south. A stationary native duplicate or a walk back to the
    # previous waypoint must not pass just because the checkpoint links a slot.
    assert born["cm"][2] - saved["cm"][2] > 15
    for before, after in ((saved, walking), (loaded, resumed)):
        assert 35 < math.dist(before["cm"], after["cm"]) < 300
        assert after["goal"] == far["to"]
    assert saved["world_ms"] == loaded["world_ms"] and saved["slot"] == loaded["slot"]
    assert math.dist(saved["cm"], loaded["cm"]) < .1
    for direct, replay in ((walking, resumed), (end, resumed_end)):
        assert direct["world_ms"] == replay["world_ms"]
        assert direct["state"] == replay["state"] and direct["goal"] == replay["goal"]
        for e in (direct, replay):
            assert not e["collision"] and abs(e["cm"][1] - e["floor_cm"]) < 2
    print("First frame: offset", round(math.dist(born["cm"], far["feet"]), 2),
          "cm from last logical read; floor error", round(abs(born["cm"][1] - born["floor_cm"]), 2), "cm")
    print("Two seconds after save, walked", round(math.dist(saved["cm"], walking["cm"]), 2),
          "cm directly and", round(math.dist(loaded["cm"], resumed["cm"]), 2), "cm after load")
    print("Direct/reload separation (2 s, 45 s):",
          *(round(math.dist(a["cm"], b["cm"]), 2) for a, b in ((walking, resumed), (end, resumed_end))), "cm")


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
    if sys.argv[1:2] == ["--arrival"]:
        compare_arrival(*(Path(arg) for arg in sys.argv[2:]))
    elif sys.argv[1:2] == ["--shift"]:
        compare_shift(*(Path(arg) for arg in sys.argv[2:]))
    elif sys.argv[1:2] == ["--body"]:
        compare_body(*(Path(arg) for arg in sys.argv[2:]))
    else:
        compare(*(Path(arg) for arg in sys.argv[1:]))
