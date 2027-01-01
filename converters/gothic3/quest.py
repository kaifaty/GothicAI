"""Extract a delivery quest and its dialogue as source data without running scripts."""


_COLUMNS = ("commands", "entities1", "entities2", "ids1", "ids2", "texts")


def _decode(data):
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16")
    if data[1:2] == b"\0":
        return data.decode("utf-16le")
    if data.startswith(b"\xef\xbb\xbf"):
        return data.decode("utf-8-sig")
    return data.decode("latin1")


def _records(files, suffix, link, quest):
    for path, member in sorted(files.items()):
        if not path.endswith(suffix):
            continue
        pairs = []
        for line in _decode(member.read()).splitlines():
            line = line.strip()
            if not line or line.startswith(("[", ";", "#")):
                continue
            # A bare key denotes an empty field. Empty cells also occupy a
            # position in each of the parallel InfoScript columns.
            key, _, value = line.partition("=")
            pairs.append((key.strip().lower(), value.strip()))
        # Match before collapsing fields so a repeated link cannot mask a hit.
        if (link, quest) not in pairs:
            continue
        fields = {}
        for key, value in pairs:
            if key in fields:
                raise ValueError(f"{path}: duplicate field {key}")
            fields[key] = value
        yield fields


def _script(info):
    if any("infoscript_" + key not in info for key in _COLUMNS):
        raise ValueError(f"{info.get('name')}: missing InfoScript column")
    columns = [info["infoscript_" + key].split(";") for key in _COLUMNS]
    if len({len(column) for column in columns}) != 1:
        raise ValueError(f"{info.get('name')}: unequal InfoScript columns")
    return [list(row) for row in zip(*columns)]


def _localized(files, keys):
    tables = [member for path, member in files.items() if path.rsplit("/", 1)[-1] == "stringtable.ini"]
    if len(tables) != 1:
        raise ValueError(f"Expected one StringTable.ini, found {len(tables)}")
    languages = []
    texts = {}
    extras = {}
    section = ""
    for line in _decode(tables[0].read()).splitlines():
        if line.startswith("["):
            section = line.strip().lower()
            continue
        key, sep, value = line.partition("=")
        if not sep:
            continue
        if section == "[locadmin_strings]" and key in keys:
            if key in texts:
                raise ValueError(f"{key}: ambiguous translation")
            # Each locale has two cells. The second can contain source data.
            cells = value.split(";")
            if len(cells) != 2 * len(languages):
                raise ValueError(f"{key}: expected two cells per language")
            texts[key] = cells[::2]
            extras[key] = cells[1::2]
        elif section == "[locadmin_languages]" and key.lower() == "languages":
            if languages:
                raise ValueError("Duplicate language declaration")
            languages = value.split(";")
    return languages, texts, extras


def _references(record, resident):
    fields = record["fields"]
    quest = record["name"]
    if not quest or fields["name"] != quest or fields["type"] != "0":
        raise ValueError(f"{quest}: expected a delivery quest")
    if not resident or fields["destinationentity"] != resident:
        raise ValueError(f"{quest}: expected delivery to {resident}")
    item = fields["deliveryentities"]
    amount = record["amount"]
    if (not item or ";" in item or record["item"] != item or type(amount) is not int
            or amount <= 0 or int(fields["deliveryamounts"]) != amount):
        raise ValueError(f"{quest}: invalid delivery item or count")

    if not fields["logtopic"]:
        raise ValueError(f"{quest}: missing journal key")
    keys = {fields["logtopic"]}
    if fields.get("logtext"):
        keys.add(fields["logtext"])
    names = set()
    resident_speech = False
    for info in record["infos"]:
        data = info["fields"]
        name = data["name"]
        if not name or name in names or not data["owner"] or data["quest"] != quest:
            raise ValueError(f"{quest}: ambiguous or disconnected info {name}")
        names.add(name)
        if not data["conditiontype"] or not data["infotype"] or info["script"] != _script(data):
            raise ValueError(f"{name}: invalid dialogue conditions or action rows")
        for command, _, _, _, _, key in info["script"]:
            if key:
                keys.add(key)
            if command.lower().startswith("say"):
                if not key:
                    raise ValueError(f"{name}: missing speech key")
                if data["owner"] == resident:
                    resident_speech = True
    if record["info_names"] != [info["fields"]["name"] for info in record["infos"]]:
        raise ValueError(f"{quest}: missing or mismatched dialogue records")
    if not resident_speech:
        raise ValueError(f"{quest}: missing dialogue for {resident}")
    return keys


def validate_quest(record, resident_name):
    """Recheck the dialogue links using only the published extension."""
    try:
        keys = _references(record, resident_name)
        languages = record["languages"]
        if (not isinstance(languages, list) or not languages
                or not all(isinstance(s, str) and s for s in languages)
                or len({s.lower() for s in languages}) != len(languages)):
            raise ValueError("Invalid language columns")
        for column in ("texts", "text_extras"):
            for key in sorted(keys):
                values = record[column].get(key)
                if (not isinstance(values, list) or len(values) != len(languages)
                        or not all(isinstance(s, str) for s in values)
                        or (column == "texts" and not any(values))):
                    raise ValueError(f"{key}: missing or invalid localized {column}")
            if record[column].keys() != keys:
                raise ValueError(f"Unreferenced quest {column}")
    except (KeyError, TypeError, AttributeError) as error:
        raise ValueError(f"Invalid quest record: {error}") from error


def read_quest(family, quest_name, resident_name):
    matches = list(_records(family("Quests"), ".quest", "name", quest_name))
    if len(matches) != 1:
        raise ValueError(f"{quest_name}: expected one quest, found {len(matches)}")
    fields = matches[0]
    infos = [dict(fields=i, script=_script(i))
             for i in _records(family("Infos"), ".info", "quest", quest_name)]
    try:
        result = dict(name=quest_name, fields=fields, item=fields["deliveryentities"],
                      amount=int(fields["deliveryamounts"]), infos=infos,
                      info_names=[i["fields"]["name"] for i in infos])
        keys = _references(result, resident_name)
    except KeyError as error:
        raise ValueError(f"{quest_name}: missing field {error}") from error
    result["languages"], result["texts"], result["text_extras"] = _localized(family("Strings"), keys)
    validate_quest(result, resident_name)
    return result
