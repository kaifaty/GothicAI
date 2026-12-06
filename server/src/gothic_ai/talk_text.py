"""Player-facing notices for conversations. Format a complete sentence with the game's display names."""

from .gamedata import session_language

_NOTICES = {
    "ru": {
        "server_error": "сбой сервера ({error})",
        "no_listener": "Рядом некому ответить",
        "refused": "{npc} не хочет говорить",
        "murder": "{npc} не хочет говорить: знает об убийстве. Жертва: {victim}",
        "unknown_victim": "неизвестно",
    },
    "pl": {
        "server_error": "błąd serwera ({error})",
        "no_listener": "W pobliżu nie ma nikogo, kto mógłby odpowiedzieć",
        "refused": "{npc} nie chce rozmawiać",
        "murder": "{npc} nie chce rozmawiać, bo wie o zabójstwie. Ofiara: {victim}",
        "unknown_victim": "nieznana",
    },
}


def notice(key: str, **names: str) -> str:
    templates = _NOTICES.get(session_language(), _NOTICES["ru"])
    return templates[key].format(**names)
