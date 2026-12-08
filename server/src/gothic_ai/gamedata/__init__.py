"""Readers for original game data (dialog lines, ...)."""

import os

_ASCII_UPPER = str.maketrans("abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ")


def script_symbol(name: str) -> str:
    """Daedalus folds ASCII case. U+0080..U+00FF preserve the original symbol bytes in JSON."""
    return name.translate(_ASCII_UPPER)


def session_language() -> str:
    """The launcher passes the resolved game language to each server process."""
    return os.environ.get("GAME_LANG") or os.getenv("GOTHIC_DUB_LANG") or "ru"


def speech_instruction() -> str:
    tag = session_language()
    language = {"ru": "Russian", "pl": "Polish"}.get(tag, tag)
    return f"Write every spoken line in {language}, including dialogue returned in tool arguments."
