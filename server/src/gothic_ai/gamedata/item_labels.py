"""English item labels for NPC descriptions in the Gothic II world."""

import json
import logging
import os
from pathlib import Path

from . import script_symbol

# Canonical program record of the English Steam edition of Night of the Raven.
ENGLISH_PROGRAM = "03fbf779b9bd5b6546660b999144788aabe2d2d54cb74b8f8d2aff9762165c96"
# The introductory chest works in a single-install setup without a local reference snapshot.
CAVALORN_ITEMS = {
    "ITMW_1H_VLK_DAGGER": "Dagger",
    "ITMI_GOLD": "Gold",
    "ITPO_HEALTH_01": "Potion — Essence of Healing",
}


def english_item_labels() -> dict[str, str]:
    data = Path(os.environ.get("GOTHIC_AI_DATA", Path.home() / ".local" / "share" / "gothic-ai"))
    path = data / "reference" / "en" / "items.json"
    labels = CAVALORN_ITEMS.copy()
    try:
        snapshot = json.loads(path.read_bytes())
        if (snapshot["format"], snapshot["version"], snapshot["sha256"]) != (
            "gothic-npc-snapshot-items", 1, ENGLISH_PROGRAM,
        ):
            raise ValueError("expected an item snapshot from the English Gothic II program")
        captured = {}
        for record in snapshot["records"]:
            if record["status"] == "captured":
                fields = record["fields"]
                # Snapshot v1 preserves original bytes as Latin-1 code points.
                words = (
                    fields[key].encode("latin1").decode("cp1252").strip() for key in ("name", "description")
                )
                label = " — ".join(dict.fromkeys(word for word in words if word))
                if label:
                    captured[script_symbol(record["symbol"])] = label
        labels.update(captured)
    except FileNotFoundError:
        pass
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        logging.getLogger(__name__).warning("Cannot read English item reference %s: %s", path, error)
    return labels
