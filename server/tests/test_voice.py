import asyncio
import base64
import json
import math
import struct
import sys
from contextlib import asynccontextmanager
from types import SimpleNamespace
from unittest.mock import AsyncMock, Mock

import pytest
from websockets.asyncio.client import connect
from websockets.asyncio.server import serve

from gothic_ai.dialogue import DialogueManager
from gothic_ai.game import GameServer
from gothic_ai.journal import Journal
from gothic_ai.llm import FakeBackend, FakeStep, OffBackend
from gothic_ai.persona import PersonaProvider
from gothic_ai.protocol import PROTOCOL_VERSION
from gothic_ai.session import run_session
from gothic_ai.talk import TalkDesk
from gothic_ai.tts import TtsClient
from gothic_ai.voice import LAUGH, MIC_DENIED, AsrClient, VoiceInput, laughter
from gothic_ai.voice_audio import Microphone, PlayerAudio
from tests.fake_game import FakeGame, connected
from tests.test_dialogue import XARDAS, _until
from tests.test_tts import fake_tts

XARDAS_NEAR = {
    "id": XARDAS,
    "name": "Ксардас",
    "distance": 300.0,
    "in_view": True,
    "state": "ZS_STAND_ARMSCROSSED",
}


class FakeSource:
    """Says its whole recording the moment the key goes down."""

    rate = 16000

    def __init__(self, pcm: bytes) -> None:
        self.pcm = pcm
        self.recording = False

    def start(self, on_chunk) -> None:
        self.recording = True
        for i in range(0, len(self.pcm), 3200):
            on_chunk(self.pcm[i : i + 3200])

    def stop(self) -> None:
        self.recording = False


def speech(seconds: float = 1.0) -> bytes:
    n = int(seconds * 16000)
    return struct.pack(f"<{n}h", *(int(8000 * math.sin(i / 10)) for i in range(n)))


@asynccontextmanager
async def fake_asr(text: str = "Дай мне зелье", laughing: float | None = None):
    """ASR service stand-in: a partial per audio chunk, then `text` as the final."""
    utterances: list[int] = []

    async def handler(ws) -> None:
        await ws.send(json.dumps({"type": "hello", "service": "fake-asr"}))
        size = 0
        async for raw in ws:
            if isinstance(raw, bytes):
                size += len(raw)
                words = text.split()[: size // 3200]
                await ws.send(json.dumps({"type": "partial", "text": " ".join(words)}))
                continue
            msg = json.loads(raw)
            if msg["type"] == "start":
                size = 0
            elif msg["type"] == "end":
                utterances.append(size)
                await ws.send(json.dumps({
                    "type": "final", "text": text, "provider": "fake", "laughing": laughing
                }))

    async with serve(handler, "127.0.0.1", 0) as server:
        port = server.sockets[0].getsockname()[1]
        yield f"ws://127.0.0.1:{port}", utterances


async def test_host_turns_keep_player_context_and_voice_on_the_same_reply(monkeypatch):
    async with fake_asr("Open the gate.") as (a, recorded), fake_tts() as (t, voiced):
        llm = FakeBackend(script=[FakeStep("[friendly] Yes."), FakeStep("Wait.")], delay=0)
        env = SimpleNamespace(
            args=None, state=None, world_pack=None, graph=None, place_book=None,
            personas=PersonaProvider(None),
            llm=llm, asr=AsrClient(a), tts=TtsClient(t), budget=None,
        )
        server = GameServer(port=0, on_link=lambda link: run_session(env, link))
        task = asyncio.create_task(server.serve_forever())
        try:
            await server.started.wait()
            async with connect(f"ws://127.0.0.1:{server.port}/coop") as ws, asyncio.timeout(5):
                await ws.send(json.dumps(dict(type="hello", protocol=PROTOCOL_VERSION, client="coop",
                                              codepage="UTF-8")))
                npc = dict(type="npc_turn", npc=XARDAS, name="Xardas", addressee="3")
                one = dict(npc, turn=1, participant=11, speaker="1", witnesses=[22], text="Ready?")
                two = dict(npc, turn=2, participant=22, speaker="2", witnesses=[],
                           pcm=base64.b64encode(speech()).decode())
                catalog = dict(type="mod_catalog", facts=[dict(fact_id="market", text="Market open")])
                # Replace the snapshot while recognition is pending. Each turn keeps its own copy.
                for msg in (one, one, catalog, two, dict(type="mod_catalog", facts=[])):
                    await ws.send(json.dumps(msg))
                replies = [json.loads(await ws.recv()) for _ in range(2)]
                assert server.link is None
                assert {r["turn"]: r["text"] for r in replies} == {1: "Yes.", 2: "Wait."}
                assert all(r["type"] == "npc_reply" and base64.b64decode(r["wav"])[:4] == b"RIFF"
                           for r in replies)
                assert recorded == [32000] and len(voiced) == 2
                assert [messages[-1].content for _, messages, _ in llm.calls] == ["Ready?", "Open the gate."]
                assert "Participant 11 (actor 1)" in llm.calls[0][1][0].content
                assert "Witness participants: [22]" in llm.calls[0][1][0].content
                assert "Participant 22 (actor 2)" in llm.calls[1][1][0].content
                assert "Market open" not in llm.calls[0][1][0].content
                assert "Shared fact: Market open" in llm.calls[1][1][0].content
                # Two NPCs can use the same persona. Only entity 3 observed this action.
                deed = dict(fact_id="delivery", scope="npc", subject="PARTICIPANT:11", text="Brought herbs",
                            tags=["target:3", "actor:Ivo", "attitude:positive", "witness:3"])
                await ws.send(json.dumps(dict(type="mod_catalog", facts=[deed])))
                observer = FakeBackend("Thanks.", delay=0)
                monkeypatch.setattr(llm, "stream", observer.stream)
                for turn, actor in ((3, "3"), (4, "4")):
                    await ws.send(json.dumps(dict(one, turn=turn, addressee=actor)))
                    assert json.loads(await ws.recv())["turn"] == turn
                    assert ("Brought herbs" in observer.calls[-1][1][0].content) == (actor == "3")
                monkeypatch.setattr(llm, "stream", OffBackend().stream)
                await ws.send(json.dumps(dict(one, turn=5)))
                error = dict(type="npc_reply", turn=5, text="", error="unavailable")
                assert json.loads(await ws.recv()) == error
        finally:
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)
            await env.asr.aclose()
            await env.tts.aclose()


async def test_push_to_talk_anywhere_becomes_the_heros_phrase_to_whom_he_looks_at():
    fake = FakeGame()
    llm = FakeBackend("Держи.", delay=0)
    entries: list[dict] = []
    async with fake_asr() as (url, utterances), connected(fake) as link:
        journal = Journal(entries.append)
        dialogue = DialogueManager(link, llm, PersonaProvider(None), journal=journal)
        talk = TalkDesk(link, dialogue)
        voice = VoiceInput(link, talk.hear, FakeSource(speech()), AsrClient(url), journal=journal)
        await fake.roster(XARDAS_NEAR)
        await fake.send(type="ptt_start", focus=XARDAS)
        await _until(lambda: voice.active is not None and voice.active.focus == XARDAS)
        await fake.send(type="ptt_stop")
        await _until(lambda: fake.said == ["Держи."])

        assert fake.transcripts == ["Дай мне зелье"]
        assert (fake.heard[0]["to"], fake.heard[0]["to_name"]) == (XARDAS, "Ксардас")
        assert fake.partials[:2] == ["Дай", "Дай мне"]  # streamed while the key was held
        assert utterances == [32000]
        assert "recognizing" in fake.statuses
        assert llm.calls[-1][1][-1].content == "Дай мне зелье"
        player = entries[0]
        assert (player["kind"], player["text"], player["via"]) == ("player", "Дай мне зелье", "voice")
        assert player["name"] == "Ксардас" and "asr" in player and player["latency_s"] >= 0
        assert player["by"] == "focus"


@pytest.mark.parametrize(
    ("text", "laughs"),
    [
        ("Ха-ха-ха-ха.", True),  # Inworld on the hero's laughter, 2026-11-01
        ("Ха-ха-ха.", True),
        ("Ахаха!", True),
        ("Хи-хи", True),
        ("Хе-хе-хе", True),
        ("Гы-гы.", True),
        ("Ха!", False),
        ("Ах.", False),
        ("Ага.", False),
        ("Уэ.", False),
        ("Ха-ха, ну ты лошара.", False),
        ("Хорошо.", False),
        ("", False),
    ],
)
def test_laughter_is_laughter_alone(text, laughs):
    assert laughter(text) is laughs


async def test_laughter_is_said_as_a_laugh_not_as_words():
    fake = FakeGame()
    llm = FakeBackend("Чего ржёшь?", delay=0)
    entries: list[dict] = []
    async with fake_asr("Ха-ха-ха.") as (url, _), connected(fake) as link:
        journal = Journal(entries.append)
        dialogue = DialogueManager(link, llm, PersonaProvider(None), journal=journal)
        talk = TalkDesk(link, dialogue)
        voice = VoiceInput(link, talk.hear, FakeSource(speech()), AsrClient(url), journal=journal)
        await fake.roster(XARDAS_NEAR)
        await fake.send(type="ptt_start", focus=XARDAS)
        await _until(lambda: voice.active is not None)
        await fake.send(type="ptt_stop")
        await _until(lambda: fake.said == ["Чего ржёшь?"])

        assert fake.transcripts == [LAUGH]
        assert llm.calls[-1][1][-1].content == LAUGH
        assert (entries[0]["text"], entries[0]["heard"]) == (LAUGH, "Ха-ха-ха.")


@pytest.mark.parametrize(
    ("text", "laughing", "expected"),
    [
        ("Ха-ха-ха.", 0.1, LAUGH),
        ("Ха-ха-ха.", 0.99, LAUGH),
        ("", 0.9, LAUGH),
        ("Ха-ха, ну ты лошара.", 0.987, "(смеясь) Ха-ха, ну ты лошара."),
        ("Привет.", 0.9, "(смеясь) Привет."),
        ("Привет.", 0.89, "Привет."),
        ("Привет.", None, "Привет."),
        ("", 0.89, None),
        ("", None, None),
    ],
)
async def test_voice_uses_laughing_score_and_keeps_the_recognized_text_in_details(
    text, laughing, expected
):
    fake = FakeGame()
    heard: list[tuple] = []
    async with fake_asr(text, laughing) as (url, _), connected(fake) as link:
        asr = AsrClient(url)
        voice = VoiceInput(link, lambda *args: heard.append(args), FakeSource(speech()), asr)
        voice.start(XARDAS)
        voice.stop(recognize=True)
        if expected is None:
            await _until(lambda: fake.statuses[-1:] == ["notice"])
            assert heard == []
            assert fake.received[-1]["detail"] == "Не расслышал. Удерживайте T, пока говорите"
        else:
            await _until(lambda: len(heard) == 1)
            phrase, focus, details = heard[0]
            assert (phrase, focus) == (expected, XARDAS)
            if laughing is None:
                assert "laughing" not in details
            else:
                assert details["laughing"] == round(laughing, 2)
            if expected != text:
                assert details["heard"] == text
            else:
                assert "heard" not in details
        await asr.aclose()


async def test_words_spoken_with_laughter_reach_talk_hear_with_parentheses():
    fake = FakeGame()
    llm = FakeBackend("Очень смешно.", delay=0)
    entries: list[dict] = []
    async with fake_asr("Ну ты лошара.", 0.98) as (url, _), connected(fake) as link:
        journal = Journal(entries.append)
        dialogue = DialogueManager(link, llm, PersonaProvider(None), journal=journal)
        talk = TalkDesk(link, dialogue)
        asr = AsrClient(url)
        voice = VoiceInput(link, talk.hear, FakeSource(speech()), asr, journal=journal)
        await fake.roster(XARDAS_NEAR)
        voice.start(XARDAS)
        voice.stop(recognize=True)
        await _until(lambda: fake.said == ["Очень смешно."])

        assert fake.transcripts == ["(смеясь) Ну ты лошара."]
        assert llm.calls[-1][1][-1].content == "(смеясь) Ну ты лошара."
        assert entries[0]["heard"] == "Ну ты лошара."
        assert entries[0]["laughing"] == 0.98
        await asr.aclose()


async def test_short_tap_is_cancelled_without_recognition():
    fake = FakeGame()
    async with fake_asr() as (url, utterances), connected(fake) as link:
        source = FakeSource(speech())
        voice = VoiceInput(link, lambda *a: None, source, AsrClient(url))
        await fake.send(type="ptt_start")
        await _until(lambda: voice.active is not None)
        await fake.send(type="ptt_cancel")
        await _until(lambda: voice.active is None)
        await asyncio.sleep(0.1)
        assert not source.recording and utterances == [] and fake.transcripts == []


async def test_silent_microphone_and_missing_service_are_reported(monkeypatch):
    # Windows can retry a refused TCP connection longer than the test's entire deadline.
    connect = AsyncMock(side_effect=ConnectionRefusedError("ASR unavailable"))
    monkeypatch.setattr("gothic_ai.voice.connect", connect)
    fake = FakeGame()
    entries: list[dict] = []
    async with connected(fake) as link:
        voice = VoiceInput(
            link,
            lambda *a: None,
            FakeSource(bytes(32000)),
            AsrClient("ws://asr.invalid"),
            journal=Journal(entries.append),
        )
        await fake.send(type="ptt_start")
        await _until(lambda: voice.active is not None)
        await fake.send(type="ptt_stop")
        await _until(lambda: fake.statuses[-1:] == ["error"])
        assert any(m.get("detail") == MIC_DENIED for m in fake.received if m["type"] == "chat_status")

        voice.source = FakeSource(speech())
        await fake.send(type="ptt_start")
        await fake.send(type="ptt_stop")
        await _until(lambda: sum(s == "error" for s in fake.statuses) == 2)
        assert "ASR-сервис недоступен" in fake.received[-1]["detail"]
        assert connect.await_count == 4  # One start per recording, then two attempts to finish speech.
        assert [e["kind"] for e in entries] == ["voice_error", "voice_error"]
        assert entries[0]["detail"] == MIC_DENIED


async def test_the_bench_says_a_recording_for_the_hero_only_when_files_are_allowed(tmp_path):
    import wave

    rec = tmp_path / "hero.wav"
    with wave.open(str(rec), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(speech(0.3))
    fake = FakeGame()
    heard: list[str] = []
    async with fake_asr("Я от Ли") as (url, utterances), connected(fake) as link:
        mic = FakeSource(speech())
        voice = VoiceInput(link, lambda text, *a: heard.append(text), mic, AsrClient(url), files=True)
        await fake.send(type="ptt_start", audio=str(rec))
        await _until(lambda: voice.active is not None)
        await asyncio.sleep(0.5)  # the recording is said at speaking pace
        await fake.send(type="ptt_stop")
        await _until(lambda: heard == ["Я от Ли"])
        assert not mic.recording and utterances == [9600]
        chunks = [m for m in fake.received if m["type"] == "ptt_audio"]
        assert [m["sequence"] for m in chunks] == list(range(15))
        assert all(m["rate"] == 16000 and len(base64.b64decode(m["data"])) == 640 for m in chunks)
        assert b"".join(base64.b64decode(m["data"]) for m in chunks) == speech(0.3)
        assert 250_000 <= chunks[-1]["received_at_us"] - chunks[0]["received_at_us"] <= 450_000

        voice.files = False
        await fake.send(type="ptt_start", audio=str(rec))
        await _until(lambda: fake.statuses[-1:] == ["error"])
        assert voice.active is None and "--voice-files" in fake.received[-1]["detail"]


@asynccontextmanager
async def capturing_asr(*, drop_first: bool = False):
    starts: list[dict] = []
    recordings: list[bytes] = []

    async def handler(ws):
        pcm = b""
        async for raw in ws:
            if isinstance(raw, bytes):
                pcm += raw
                continue
            msg = json.loads(raw)
            if msg["type"] == "start":
                starts.append(msg)
                pcm = b""
            elif msg["type"] == "end":
                recordings.append(pcm)
                if drop_first and len(starts) == 1:
                    await ws.close()
                    return
                await ws.send(json.dumps({"type": "final", "text": "Привет", "provider": "fake"}))

    async with serve(handler, "127.0.0.1", 0) as server:
        port = server.sockets[0].getsockname()[1]
        yield f"ws://127.0.0.1:{port}", starts, recordings


@pytest.mark.parametrize("hints", [None, [], ["Ватрас", "Лотара", "Хориниса"]])
@pytest.mark.parametrize("language", ["ru", "pl"])
async def test_asr_start_includes_only_nonempty_hints(hints, language, monkeypatch):
    monkeypatch.setenv("GOTHIC_DUB_LANG", language)
    async with capturing_asr() as (url, starts, _):
        asr = AsrClient(url)
        session = await asr.open(24000, hints=hints)
        await session.finish()
        expected = {"type": "start", "lang": language, "sample_rate": 24000, "format": "pcm16"}
        if hints:
            expected["hints"] = hints
        assert starts == [expected]
        await asr.aclose()


async def test_asr_restarts_with_the_same_hints_and_recording():
    async with capturing_asr(drop_first=True) as (url, starts, recordings):
        asr = AsrClient(url)
        hints = ["Ксардас", "Ксардаса"]
        session = await asr.open(16000, hints=hints)
        hints.append("Декстер")
        pcm = speech()
        await session.feed(pcm)
        result = await session.finish()
        assert result.text == "Привет" and result.laughing is None
        assert len(starts) == 2
        assert starts[0] == starts[1]
        assert starts[0]["hints"] == ["Ксардас", "Ксардаса"]
        assert recordings == [pcm, pcm]
        await asr.aclose()


async def test_voice_without_a_hint_source_omits_hints():
    fake = FakeGame()
    heard = []
    async with capturing_asr() as (url, starts, _), connected(fake) as link:
        asr = AsrClient(url)
        voice = VoiceInput(link, lambda *args: heard.append(args), FakeSource(speech()), asr)
        await fake.send(type="ptt_start", focus=XARDAS)
        await _until(lambda: voice.active is not None)
        await fake.send(type="ptt_stop")
        await _until(lambda: len(heard) == 1)
        assert len(starts) == 1 and "hints" not in starts[0]
        await asr.aclose()


async def test_voice_snapshots_hints_once_per_start_with_the_heros_focus():
    fake = FakeGame()
    heard, focuses = [], []
    names = ["Ксардас", "Ксардаса"]

    def hints(focus):
        focuses.append(focus)
        return names

    async with capturing_asr() as (url, starts, _), connected(fake) as link:
        asr = AsrClient(url)
        voice = VoiceInput(
            link, lambda *args: heard.append(args), FakeSource(speech()), asr, hints=hints
        )
        voice.start(XARDAS.lower())
        assert focuses == [XARDAS]
        names[:] = ["Ватрас"]  # the roster may change before the streaming task starts
        voice.stop(recognize=True, focus="MIL_LOTHAR")
        await _until(lambda: len(heard) == 1)
        assert starts[0]["hints"] == ["Ксардас", "Ксардаса"]
        assert heard[0][1] == "MIL_LOTHAR"
        assert focuses == [XARDAS]

        voice.start()
        voice.stop(recognize=True)
        await _until(lambda: len(heard) == 2)
        assert focuses == [XARDAS, None]
        assert starts[1]["hints"] == ["Ватрас"]
        await asr.aclose()


@pytest.mark.parametrize("ending", ["ptt_stop", "ptt_cancel", "loading", "watchdog"])
async def test_player_audio_stops_with_the_utterance_and_ignores_late_callbacks(monkeypatch, ending):
    from gothic_ai import voice as voice_module

    monkeypatch.setattr(voice_module, "MAX_SECONDS", 0.08 if ending == "watchdog" else 10)
    fake = FakeGame()
    callback = None
    source = FakeSource(b"")

    def start(on_chunk):
        nonlocal callback
        callback = on_chunk

    source.start = start
    async with fake_asr() as (url, _), connected(fake) as link:
        asr = AsrClient(url)
        voice = VoiceInput(link, lambda *args: None, source, asr)
        await fake.send(type="ptt_start")
        await _until(lambda: callback is not None)
        chunks = [speech(0.02), speech(0.02)[::-1]]
        for chunk in chunks:
            callback(chunk)
        await _until(lambda: len([m for m in fake.received if m["type"] == "ptt_audio"]) == 2)
        received = [m for m in fake.received if m["type"] == "ptt_audio"]
        assert [m["sequence"] for m in received] == [0, 1]
        assert [base64.b64decode(m["data"]) for m in received] == chunks
        if ending != "watchdog":
            await fake.send(type=ending)
        await _until(lambda: voice.active is None)
        callback(speech(0.02))
        await asyncio.sleep(0.04)
        assert [m for m in fake.received if m["type"] == "ptt_audio"] == received
        await asr.aclose()


@pytest.mark.parametrize("blocked", ["asr", "game", "disabled"])
async def test_player_audio_and_asr_are_independent(monkeypatch, blocked):
    fake = FakeGame()
    callback = None
    source = FakeSource(b"")
    gate = asyncio.Event()

    def start(on_chunk):
        nonlocal callback
        callback = on_chunk

    source.start = start
    async with capturing_asr() as (url, _, recordings), connected(fake) as link:
        asr = AsrClient(url)
        original_open, original_send = asr.open, link.send

        async def open_asr(*args, **kwargs):
            if blocked == "asr":
                await gate.wait()
            return await original_open(*args, **kwargs)

        async def send(cmd):
            if blocked == "game" and cmd.type == "ptt_audio":
                await gate.wait()
            await original_send(cmd)

        monkeypatch.setattr(asr, "open", open_asr)
        monkeypatch.setattr(link, "send", send)
        voice = VoiceInput(link, lambda *args: None, source, asr, player_face=blocked != "disabled")
        voice.start()
        pcm = speech(0.02)
        callback(pcm)
        if blocked == "asr":
            await _until(lambda: any(m["type"] == "ptt_audio" for m in fake.received))
            gate.set()
        else:
            # ASR reaches its final answer even with game transport blocked or disabled.
            await asyncio.sleep(0.02)
        voice.stop(recognize=True)
        await _until(lambda: recordings == [pcm])
        if blocked != "asr":
            assert not any(m["type"] == "ptt_audio" for m in fake.received)
        gate.set()
        await asr.aclose()


def test_microphone_requests_20ms_pcm_blocks(monkeypatch):
    stream = Mock()
    raw_input_stream = Mock(return_value=stream)
    monkeypatch.setitem(sys.modules, "sounddevice", SimpleNamespace(RawInputStream=raw_input_stream))
    microphone = Microphone(rate=24000)
    try:
        microphone.start(lambda data: None)
        kwargs = raw_input_stream.call_args.kwargs
        assert kwargs["blocksize"] == microphone.rate // 50
    finally:
        microphone.stop()


async def test_player_audio_rejects_late_callbacks_after_stop():
    audio = PlayerAudio(SimpleNamespace(send=AsyncMock()), rate=16000)
    try:
        audio.stop()
        audio.feed(b"\x01\x02", 123)
        await asyncio.sleep(0)  # run the posted callback with the sender already cancelled
        assert audio._queue.empty()
    finally:
        audio._task.cancel()
        await asyncio.gather(audio._task, return_exceptions=True)


async def test_player_audio_cancels_prequeued_chunks_at_stop():
    link = SimpleNamespace(send=AsyncMock())
    audio = PlayerAudio(link, rate=16000)
    try:
        audio._enqueue(b"\x01\x02", 123)
        assert audio._queue.qsize() == 1
        audio.stop()
        await asyncio.sleep(0)  # let a sender lacking cancellation drain its prequeued chunk
        link.send.assert_not_awaited()
    finally:
        audio._task.cancel()
        await asyncio.gather(audio._task, return_exceptions=True)


async def _host_contract(binary, folder):
    """Run the C++ meadow against a loopback server and deterministic voice fixtures."""
    from gothic_ai.protocol import NpcTurn
    from gothic_ai.tts import Speech

    question = (folder / "question.txt").read_text(encoding="utf-8")
    public = (folder / "public.txt").read_text(encoding="utf-8")
    private = (folder / "private.txt").read_text(encoding="utf-8")
    transcript = (folder / "voice.txt").read_text(encoding="utf-8")
    seen, sent = [], []

    async def speak(text, *_):
        filename = {public: "public.wav", private: "private.wav", "Too late.": "public.wav"}[text]
        return Speech((folder / filename).read_bytes(), 1, "fixture", 0)

    async def stream(*, messages, **kwargs):
        line = messages[-1].content
        if line == "Disconnect":
            await asyncio.sleep(30)
        if line == "Delayed":
            await asyncio.sleep(0.1)
        reply = {question: public, transcript: private, "Delayed": "Too late."}[line]
        async for part in FakeBackend(reply, delay=0).stream(messages=messages, **kwargs):
            yield part

    async def host(link):
        assert link.hello.game_id == "empty_game"
        link.listeners.append(lambda msg: seen.append(msg) if isinstance(msg, NpcTurn) else None)
        send = link.send

        async def send_and_drop(reply):
            await send(reply)
            sent.append(reply.turn)
            if reply.turn == 3:
                # The original speaker has left. The other player is still waiting.
                await asyncio.sleep(0.3)
                await link._conn.close()

        link.send = send_and_drop
        await run_session(env, link)

    async with fake_asr(transcript) as (url, recorded):
        env = SimpleNamespace(
            args=None, state=None, world_pack=None, graph=None, place_book=None,
            personas=PersonaProvider(None),
            llm=SimpleNamespace(stream=stream), asr=AsrClient(url),
            tts=SimpleNamespace(speak=speak), budget=None,
        )
        server = GameServer(port=0, on_link=host)
        task = asyncio.create_task(server.serve_forever())
        try:
            await server.started.wait()
            (folder / "port").write_text(str(server.port), encoding="ascii")
            proc = await asyncio.create_subprocess_exec(binary, "--speech", folder, cwd=binary.parents[1])
            assert await proc.wait() == 0
            assert [m.turn for m in seen] == [1, 2, 3, 4]
            assert [m.participant for m in seen] == [11, 22, 11, 22]
            assert seen[0].witnesses == [22] and seen[1].witnesses == []
            assert seen[0].speaker != seen[1].speaker and len({m.addressee for m in seen}) == 1
            pcm = (folder / "voice.pcm").read_bytes()
            assert base64.b64decode(seen[1].pcm) == pcm and recorded == [len(pcm)]
            assert sorted(sent) == [1, 2, 3]
            print("Host contract passed: four turns, delayed reply sent, disconnected during turn four")
        finally:
            await env.asr.aclose()
            task.cancel()
            await asyncio.gather(task, return_exceptions=True)


async def _memory_contract(binary, folder):
    """Check the host's saved facts, the model's actual input and the reply sent for each speaker."""
    from gothic_ai.protocol import ModCatalog, NpcTurn

    stages = ("help", "theft", "rumor", "reconnect", "transition", "rollback")
    lines = {
        "positive": "Иво, спасибо за траву!",
        "neutral": "Что желаешь купить?",
        "negative": "Страж рассказал мне про кубок. Я тебе не доверяю.",
    }
    contexts, turns, replies, catalogs = [], [], [], []

    async def stream(*, messages, **kwargs):
        context = messages[0].content
        contexts.append(context)
        # This model has no access to the stage, identities or the raw journal.
        attitude = context.split("Disposition: ")[1].splitlines()[0]
        async for part in FakeBackend(lines[attitude], delay=0).stream(messages=messages, **kwargs):
            yield part

    async def host(link):
        def receive(msg):
            if isinstance(msg, ModCatalog):
                catalogs.append([(f.text, f.subject) for f in msg.facts])
            if isinstance(msg, NpcTurn):
                turns.append(msg)

        send = link.send

        async def capture(reply):
            await send(reply)
            replies.append(reply)

        link.listeners.append(receive)
        link.send = capture
        await run_session(env, link)

    env = SimpleNamespace(
        args=None, state=None, world_pack=None, graph=None, place_book=None,
        personas=PersonaProvider(None),
        llm=SimpleNamespace(stream=stream), asr=None, tts=None, budget=None,
    )
    server = GameServer(port=0, on_link=host)
    task = asyncio.create_task(server.serve_forever())
    try:
        await server.started.wait()
        (folder / "port").write_text(str(server.port), encoding="ascii")
        proc = await asyncio.create_subprocess_exec(binary, "--memory", folder, cwd=binary.parents[1])
        assert await proc.wait() == 0
    finally:
        task.cancel()
        await asyncio.gather(task, return_exceptions=True)

    early = [("market open", ""), ("helped", "PARTICIPANT:11")]
    hidden = [*early, ("hidden ring", "PARTICIPANT:22")]
    assert catalogs == [early, hidden, [*hidden, ("stole cup", "PARTICIPANT:22")], early], catalogs
    assert len(turns) == len(replies) == len(contexts) == 12
    assert len({t.addressee for t in turns}) == 1
    assert turns[0].speaker != turns[1].speaker
    for i, (turn, context, reply) in enumerate(zip(turns, contexts, replies, strict=True)):
        stage, participant = stages[i // 2], (11, 22)[i % 2]
        assert turn.text == stage and turn.participant == participant and turn.npc == "MERCHANT"
        assert turn.speaker == turns[i % 2].speaker and turn.turn == reply.turn
        assert "Shared fact: market open" in context and "hidden ring" not in context
        informed = stage in ("rumor", "reconnect", "transition") and participant == 22
        assert ("helped" in context) == ("ты видел это сам" in context) == (participant == 11)
        assert ("stole cup" in context) == ("со слов: GUARD" in context) == informed
        attitude = "positive" if participant == 11 else "negative" if informed else "neutral"
        assert f"Disposition: {attitude}" in context and reply.text == lines[attitude]
        print("M10b", json.dumps(dict(stage=stage, participant=participant, speaker=turn.speaker,
                                      disposition=attitude, reply=reply.text), ensure_ascii=False))


if __name__ == "__main__":
    from pathlib import Path
    from tempfile import TemporaryDirectory

    from gothic_ai.tts import _wav

    with TemporaryDirectory() as tmp:
        fixture = Path(tmp)
        if sys.argv[2:] == ["--memory"]:
            asyncio.run(_memory_contract(Path(sys.argv[1]).resolve(), fixture))
            sys.exit(0)
        samples = {
            "question.txt": b"Where is the smith?", "public.txt": b"East gate.", "private.txt": b"Wormwood.",
            "public.wav": _wav(speech(0.5), 16000), "private.wav": _wav(speech(0.7), 16000),
            "voice.txt": b"Password?", "voice.pcm": speech(),
        }
        for name, data in samples.items():
            if len(sys.argv) > 2:
                data = (Path(sys.argv[2]) / name).read_bytes()
            (fixture / name).write_bytes(data)
        asyncio.run(_host_contract(Path(sys.argv[1]).resolve(), fixture))
