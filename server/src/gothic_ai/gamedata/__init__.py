"""Readers for original game data (dialog lines, ...)."""

_ASCII_UPPER = str.maketrans("abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ")


def script_symbol(name: str) -> str:
    """Daedalus folds ASCII case. U+0080..U+00FF preserve the original symbol bytes in JSON."""
    return name.translate(_ASCII_UPPER)
