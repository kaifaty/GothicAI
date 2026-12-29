"""Dialogue, voice (PTT/TTS), facial cue, and chat status protocol messages."""

from __future__ import annotations

from typing import Annotated, Literal, Self

from pydantic import Field, model_validator

from .core import _Command, _GameMessage

_PositiveId = Annotated[int, Field(strict=True, gt=0, le=0xFFFFFFFF)]
_EntityId = Annotated[str, Field(pattern=r"^[1-9][0-9]{0,19}$")]


class NpcTurn(_GameMessage):
    """One host-authorized utterance on a dedicated cooperative game connection."""

    type: Literal["npc_turn"]
    turn: _PositiveId
    participant: _PositiveId
    speaker: _EntityId
    addressee: _EntityId
    npc: str
    name: str
    witnesses: list[_PositiveId] = Field(max_length=64)
    text: str | None = None
    pcm: str | None = Field(default=None, min_length=4, max_length=682668)

    @model_validator(mode="after")
    def check_turn(self) -> Self:
        if self.speaker == self.addressee or max(int(self.speaker), int(self.addressee)) >= 2**64:
            raise ValueError("Invalid conversation actors")
        if self.participant in self.witnesses or len(set(self.witnesses)) != len(self.witnesses):
            raise ValueError("Duplicate conversation participant")
        if not self.npc.strip() or max(len(self.npc.encode()), len(self.name.encode())) > 256:
            raise ValueError("Invalid NPC identity")
        if (self.text is None) == (self.pcm is None):
            raise ValueError("Supply text or mono PCM16")
        if self.text is not None and (not self.text.strip() or len(self.text.encode()) > 2048):
            raise ValueError("Invalid turn text")
        return self


class NpcReplyCmd(_Command):
    """Only the game host resolves the final audience for this turn."""

    type: Literal["npc_reply"] = "npc_reply"
    turn: _PositiveId
    text: str
    wav: str | None = None
    error: str | None = None


class PlayerText(_GameMessage):
    """A line the player typed (v7: into the input line, to nobody in particular). `focus` is the npc he
    looks at, if any; the server decides whom it is said to (talk.py)."""

    type: Literal["player_text"]
    text: str
    focus: str | None = None


class PttStart(_GameMessage):
    """The player pressed the push-to-talk key, anywhere (v7): start recording. Followed by `ptt_stop`
    (recognize what was said) or `ptt_cancel` (it was a short tap). `focus`: the npc he looks at."""

    type: Literal["ptt_start"]
    focus: str | None = None
    # the test bench: the hero says this recording (a 16-bit mono wav on the server's machine) instead
    # of the microphone; the server takes it only when started with --voice-files
    audio: str | None = None


class PttStop(_GameMessage):
    type: Literal["ptt_stop"]
    focus: str | None = None


class PttCancel(_GameMessage):
    type: Literal["ptt_cancel"]
    focus: str | None = None


class LineVoice(_GameMessage):
    """A line of the director's own (a dialog of the story graph, v26) the npc is about to say: the server
    voices `text` in the npc's voice and streams it for this `line` (say with stream, say_audio, say_end), as
    for the npc's own lines; without a voice it stays a subtitle. `name`: the npc's name in the game."""

    type: Literal["line_voice"]
    npc: str
    name: str = ""
    line: str
    text: str


class LineStarted(_GameMessage):
    """The npc started speaking a line sent with `say` (`voiced`: aloud, with its audio)."""

    type: Literal["line_started"]
    npc: str
    line: str
    voiced: bool = False


# v9: how the npc looks while it says a line (and a moment after): a face of the game's heads
Mood = Literal["neutral", "friendly", "angry", "hostile", "afraid", "pain"]

MOODS: tuple[Mood, ...] = ("neutral", "friendly", "angry", "hostile", "afraid", "pain")

Cue = Literal[
    "flash", "doubt", "smirk", "press", "disgust", "squint", "frown", "chin", "wince",
    "glance", "roll",  # v61, a compatible addition: the eyes of the own head
]


class SayCue(_Command):
    cue: Cue
    word: int = Field(ge=0)


class SayLeak(_Command):
    felt: Literal["friendly", "angry", "hostile", "afraid", "pain"]
    half: Literal["upper", "lower"]
    word: int = Field(ge=0)


class SayCmd(_Command):
    """One line (usually a sentence) for the npc to speak, controlled or (v6) free; shown as a subtitle.
    Aloud either with
    `audio` (base64 of a 16-bit mono WAV file, the line lasts as long as it) or `stream`: the voice
    follows in `say_audio` chunks (16-bit mono PCM at `rate`) and ends with `say_end`."""

    type: Literal["say"] = "say"
    npc: str
    line: str
    text: str
    audio: str | None = None
    words: list[tuple[int, float, float]] | None = None  # v62: subtitle word index, start/end seconds
    stream: bool | None = None
    rate: int | None = None
    reply: str | None = None  # the line is part of this reply, already shown with chat_text
    # v6: said on the move, not through the npc's AI queue: it keeps running or fighting. Such lines
    # are not ordered by the game: the server sends the next one when the previous has been said.
    overlay: bool | None = None
    mood: Mood | None = None  # v9: the face while the line is said; none: the face stays as it is
    cues: list[SayCue] | None = None  # v61: gestures anchored to words in text.split()
    leak: SayLeak | None = None  # v61: a true feeling briefly breaking through a lie
    # v14: "Хм...", "Что?!" said at once while the model thinks: the npc goes on thinking after it (the
    # eyes aside)
    filler: bool | None = None
    # v15: the npc it says it to (symbol); none: the hero. The speaker turns to it first, both look at each
    # other; an overlay line only looks
    to: str | None = None


class ChatTextCmd(_Command):
    """The npc's reply as it is generated (`text` so far), shown as its subtitle; its lines (`say`
    with the same `reply`) then voice and animate it without showing the text again."""

    type: Literal["chat_text"] = "chat_text"
    npc: str
    reply: str
    text: str
    final: bool = False


class PttAudioCmd(_Command):
    """v64: live player PCM16 mono for a silent speech track, in capture order."""

    type: Literal["ptt_audio"] = "ptt_audio"
    data: str
    rate: int
    sequence: int
    received_at_us: int  # Unix microseconds at the server's source callback, for delivery timing


class SayAudioCmd(_Command):
    """A chunk of a streamed line's voice: base64 of 16-bit mono PCM."""

    type: Literal["say_audio"] = "say_audio"
    npc: str
    line: str
    data: str
    words: list[tuple[int, float, float]] | None = None  # v62: times from the line's first audio


class SayFaceCmd(_Command):
    """v63: the face track of a line, from its voice (Audio2Face): frame i is at i/fps seconds from its
    first sample; `data` is base64 of one byte per shape (`shapes` order) per frame, weight = byte/255. It
    comes after the line's `say`, before its first `say_audio`. `emotion`: the label it was made with."""

    type: Literal["say_face"] = "say_face"
    npc: str
    line: str
    fps: int
    shapes: list[str]
    data: str
    emotion: str | None = None


class SayEndCmd(_Command):
    """The streamed voice of a line is complete (`audio_s` long), or broke off with `error`."""

    type: Literal["say_end"] = "say_end"
    npc: str
    line: str
    audio_s: float | None = None
    error: str | None = None


ChatStatus = Literal["recognizing", "thinking", "idle", "error", "notice"]  # notice: detail shown as is


class ChatStatusCmd(_Command):
    """A status line under the subtitles: `thinking` names the npc, the others are about the player's
    voice (`npc` empty)."""

    type: Literal["chat_status"] = "chat_status"
    npc: str = ""
    status: ChatStatus
    detail: str | None = None


class TranscriptCmd(_Command):
    """What the player says. Partial (`final=false`) while he speaks: text so far; the final one is his
    line, shown as "Ты -> `to_name`: ..." (v7: whom it is said to, decided by the server; none: to nobody)."""

    type: Literal["transcript"] = "transcript"
    text: str
    final: bool = True
    to: str | None = None
    to_name: str | None = None


class HushCmd(_Command):
    """The npc is interrupted (v7): its voice stops, its lines that have not started yet are dropped,
    its reply's subtitle keeps only what it `said`; v15: so does the subtitle of the `line` it was saying
    without a reply (to another npc)."""

    type: Literal["hush"] = "hush"
    npc: str
    reply: str | None = None
    said: str | None = None
    line: str | None = None  # v15
