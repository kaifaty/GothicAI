"""Check Genome animation channels against a resident's primary skeleton."""

from world import Reader, genome


def _motion(data):
    wrapper = genome(data)
    wrapper.expect("H", 5)
    wrapper.take(28)  # Resource metadata and source timestamps.
    events = [dict(frame=wrapper.number("H"), name=wrapper.text()) for _ in range(wrapper.number("H"))]
    motion = Reader(wrapper.take(wrapper.number()))
    wrapper.finish()
    motion.expect("4s", b"LMA ")
    motion.expect("H", 0x0101)
    motion.expect("B", 0)
    return motion, events


def _track(block, name, binding):
    count, interpolation, channel = block.read("Icc2x")
    if not count or interpolation not in (b"L", b"B", b"T") or channel not in (b"P", b"R", b"S"):
        raise ValueError(f"Unsupported or empty animation track for {name}")
    end = -1.0
    for i in range(count):
        time, *value = block.floats(5 if channel == b"R" else 4)
        # A catalogue can preserve coincident keys in source order. The
        # bound sample requires an unambiguous interpolation interval.
        if time < 0 or time < end or (binding and time == end):
            raise ValueError(f"Invalid animation key time for {name}")
        if channel == b"R" and not any(value):
            raise ValueError(f"Zero rotation quaternion for {name}")
        if i == 0:
            start = time
        end = time
    block.finish()
    return dict(bone=name, channel=channel.decode("ascii"), keys=count, start=start, end=end,
                interpolation=interpolation.decode("ascii"))


def parse_motion(data, bones=None):
    """Check the clip, optionally binding it to an already selected rig."""
    motion, events = _motion(data)
    rig = None if bones is None else {bone["name"] for bone in bones}
    parts = set()
    duplicates = set()
    tracks = []
    name = None
    while motion.pos < len(motion.data):
        kind, length, version = motion.read("III")
        block = Reader(motion.take(length))
        if (kind, version) == (1, 3):
            block.floats(10)  # Initial translation, quaternion and scale.
            block.take(40)  # The legacy bind fields are not reliable pose data.
            name = bytes(block.take(block.number())).decode("latin1")
            block.finish()
            if not name or (rig is not None and name in parts):
                raise ValueError(f"Empty or duplicate motion bone {name}")
            if name in parts:
                duplicates.add(name)
            parts.add(name)
            channels = set()
        elif (kind, version) == (2, 1):
            if name is None:
                raise ValueError("Animation channel precedes its motion bone")
            if rig is not None and name not in rig:
                raise ValueError(f"Missing motion bone {name}")
            track = _track(block, name, rig is not None)
            if track["channel"] in channels:
                raise ValueError(f"Duplicate animation channel for {name}")
            channels.add(track["channel"])
            tracks.append(track)
        else:
            raise ValueError(f"Unsupported motion chunk {kind} version {version}")
    duration = max((track["end"] for track in tracks), default=0)
    if any(track["bone"] in duplicates for track in tracks):
        raise ValueError("Ambiguous keyed motion bone")
    if rig is not None and not duration:
        raise ValueError("Animation requires a positive duration")
    if not parts:
        raise ValueError("Missing motion parts")
    # Exporters can include static helpers outside the rig. The check above
    # guarantees that no channel targets one of these unbound parts.
    result = dict(duration=duration, tracks=tracks, unbound=[] if rig is None else sorted(parts - rig))
    if events:
        result["events"] = events
    return result
