"""Player-facing notices for conversations. Format a complete sentence with the game's display names."""

from .gamedata import session_language

_NOTICES = {
    "ru": {
        "meet_wait": "{npc} будет ждать меня {place}.",
        "meet_absent": "{npc} не пришёл на обещанную встречу.",
        "meet_kept": "Я пришёл на встречу.",
        "meet_missed": "Я не пришёл на встречу.",
        "meet_no_show": "{npc} так и не пришёл.",
        "meet_topic": "Встреча: {npc}, день {day}",
        "deal_changed": "Условия изменились — посмотри ещё раз",
        "gate_unknown": "Исход сделки за проход неизвестен",
        "deal_done": "Сделка заключена",
        "gate_closed": "Проход не открыт",
        "need_lp": "Не хватает очков обучения",
        "deal_failed": "Сделка не состоялась",
        "need_goods": "Не хватает того, что ты отдаёшь",
        "payment": "Обещанное получено",
        "reward": "Награда получена",
        "task_done": "Поручение исполнено ({npc}) — вернись за наградой",
        "task_bring": "Поручение исполнено ({npc}) — вернись за наградой: осталось принести {items}",
        "server_error": "сбой сервера ({error})",
        "no_listener": "Рядом некому ответить",
        "refused": "{npc} не хочет говорить",
        "murder": "{npc} не хочет говорить: знает об убийстве. Жертва: {victim}",
        "unknown_victim": "неизвестно",
    },
    "pl": {
        "meet_wait": "{npc} będzie na mnie czekać. Miejsce i czas: {place}.",
        "meet_absent": "{npc} nie dotarł na umówione spotkanie.",
        "meet_kept": "Dotarłem na spotkanie.",
        "meet_missed": "Nie dotarłem na spotkanie.",
        "meet_no_show": "{npc} nie pojawił się na miejscu.",
        "meet_topic": "Spotkanie: {npc}, dzień {day}",
        "deal_changed": "Warunki się zmieniły. Sprawdź je ponownie.",
        "gate_unknown": "Nie wiadomo, czy uzgodniono przejście przez bramę.",
        "deal_done": "Umowa zawarta",
        "gate_closed": "Przejście pozostaje zamknięte",
        "need_lp": "Za mało punktów nauki",
        "deal_failed": "Nie doszło do wymiany",
        "need_goods": "Nie masz wszystkiego, co chcesz oddać",
        "payment": "Otrzymano obiecaną zapłatę",
        "reward": "Otrzymano nagrodę",
        "task_done": "Zadanie wykonane ({npc}). Wróć po nagrodę.",
        "task_bring": "Zadanie wykonane ({npc}). Wróć po nagrodę i przynieś: {items}.",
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
