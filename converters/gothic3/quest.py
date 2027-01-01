"""Extract Genome quests, dialogue and localization without running scripts."""


_COLUMNS = ("commands", "entities1", "entities2", "ids1", "ids2", "texts")


def _decode(data):
    if data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return data.decode("utf-16")
    if data[1:2] == b"\0":
        return data.decode("utf-16le")
    if data.startswith(b"\xef\xbb\xbf"):
        return data.decode("utf-8-sig")
    return data.decode("latin1")


def _pairs(data):
    pairs = []
    for line in _decode(data).splitlines():
        line = line.strip()
        if not line or line.startswith(("[", ";", "#")):
            continue
        # A bare key denotes an empty field. Empty cells also occupy a
        # position in each of the parallel InfoScript columns.
        key, _, value = line.partition("=")
        pairs.append((key.strip().lower(), value.strip()))
    return pairs


def _records(files, suffix, link, quest):
    for path, member in sorted(files.items()):
        if not path.endswith(suffix):
            continue
        pairs = _pairs(member.read())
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


def _translations(data, keys=None):
    languages = []
    section = ""
    for line in _decode(data).splitlines():
        if not line.strip() or line.lstrip().startswith((";", "#")):
            continue
        if line.startswith("["):
            section = line.strip().lower()
            continue
        key, sep, value = line.partition("=")
        if section == "[locadmin_strings]" and (keys is None or key in keys):
            yield languages, key, value.split(";") if sep else []
        elif section == "[locadmin_languages]" and key.lower() == "languages" and sep:
            if languages:
                raise ValueError("Duplicate language declaration")
            languages = value.split(";")


def _localized(files, keys):
    tables = [member for path, member in files.items() if path.rsplit("/", 1)[-1] == "stringtable.ini"]
    if len(tables) != 1:
        raise ValueError(f"Expected one StringTable.ini, found {len(tables)}")
    languages = []
    texts = {}
    extras = {}
    for languages, key, cells in _translations(tables[0].read(), keys):
        if key in texts:
            raise ValueError(f"{key}: ambiguous translation")
        # Each locale has two cells. The second can contain source data.
        if len(cells) != 2 * len(languages):
            raise ValueError(f"{key}: expected two cells per language")
        texts[key] = cells[::2]
        extras[key] = cells[1::2]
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


def _catalog_text(path, data, add, loss):
    for languages, key, cells in _translations(data):
        if not key or not languages or not all(languages) or len({s.lower() for s in languages}) != len(languages):
            loss(path, f"{key}: invalid translation key or languages", "text")
        elif len(cells) != 2 * len(languages):
            # Keep the original cells. A missing delimiter can shift all following languages.
            loss(path, f"{key}: expected two cells per language")
            add("text", key, path, dict(languages=languages, cells=cells))
        else:
            add("text", key, path, dict(languages=languages, texts=cells[::2], text_extras=cells[1::2]))


def _catalog_record(path, data, category, add, link, loss):
    fields = {}
    repeated = {}
    for key, value in _pairs(data):
        if key in fields:
            repeated.setdefault(key, [fields[key]]).append(value)
        else:
            fields[key] = value
    # Keep repeated values in source order without guessing which one wins.
    for key, values in repeated.items():
        if len(set(values)) > 1:
            loss(path, f"Ambiguous {category} field {key}")
            del fields[key]
    name = fields.get("name")
    if not name:
        loss(path, f"Missing {category} name", category)
        return
    record = dict(fields=fields)
    if repeated:
        record["repeated"] = repeated
    if category == "info":
        try:
            rows = _script(fields)
            record["script"] = [] if rows == [[""] * len(_COLUMNS)] else rows
        except ValueError as error:
            # Keep all six original columns, even when they cannot be aligned.
            loss(path, str(error))
    if not add(category, name, path, record):
        return
    if category == "quest":
        for field in ("logtopic", "logtext"):
            if fields.get(field):
                link("quest", name, "text", fields[field], field)
        for quest in fields.get("finishedquests", "").split(";"):
            if quest:
                link("quest", name, "quest", quest, "finishedquests")
        return
    if fields.get("quest"):
        link("info", name, "quest", fields["quest"], "quest")
    if fields.get("parent"):
        link("info", name, "info", fields["parent"], "parent")
    if "script" not in record:
        # Text references are still explicit even if the commands cannot be aligned.
        for text in fields.get("infoscript_texts", "").split(";"):
            if text:
                link("info", name, "text", text, "script")
        return
    for command, _, _, id1, _, text in record["script"]:
        action = command.lower()
        if action in ("runquest", "closequest", "succeedquest", "successquest"):
            if id1:
                link("info", name, "quest", id1, action)
            else:
                loss(path, f"{name}: missing {command} quest")
        # SaySVM, SaySound and contextual commands can use non-text operands.
        speech = action == "say"
        if text:
            link("info", name, "text", text, "speech" if speech else "script")
        elif speech:
            loss(path, f"{name}: missing speech key")


def catalog_story(files, add, link, loss):
    """Index the full archived story in source order within each record."""
    for path, member in sorted(files.items()):
        filename = path.rsplit("/", 1)[-1]
        if filename == "stringtable.ini":
            try:
                _catalog_text(path, member.read(), add, loss)
            except (OSError, ValueError) as error:
                loss(path, str(error))
        elif filename.endswith((".info", ".quest")):
            category = filename.rsplit(".", 1)[-1]
            try:
                _catalog_record(path, member.read(), category, add, link, loss)
            except (OSError, ValueError) as error:
                loss(path, str(error), category)


def voice_links(files, text_keys):
    """Yield candidate lines for Speech archive members, without choosing a runtime voice."""
    keys = {}
    for key in text_keys:
        if key.lower().startswith("info_") and len(key) > 5:
            keys.setdefault(key[5:].lower(), set()).add(key)
    if not keys:
        return
    width = max(key.count("_") + 1 for key in keys)
    for path in sorted(files):
        if not path.endswith((".ogg", ".xlip")):
            continue
        parts = path.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower().split("_")
        matches = set()
        for start in range(len(parts)):
            for end in range(start + 1, min(len(parts), start + width) + 1):
                matches.update(keys.get("_".join(parts[start:end]), ()))
        # A short identifier can be a prefix of a numbered line. Never break ties by file order.
        if matches:
            longest = max(map(len, matches))
            best = [key for key in matches if len(key) == longest]
            if len(best) == 1:
                yield best[0], path
