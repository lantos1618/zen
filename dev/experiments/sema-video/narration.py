import json
import re
import wave


_PRONUNCIATIONS = (
    (r"@meta", "at-meta"),
    (r"\bjoin_be\b", "join B E"),
    (r"\bread_ast\b", "read A S T"),
    (r"\bu8s\b", "u-eights"),
    (r"\bu8\b", "u-eight"),
    (r"\bu16\b", "u-sixteen"),
    (r"\bu32\b", "u-thirty-two"),
    (r"\be(\d)\b", lambda m: "e-" + "zero one two three four five six".split()[int(m.group(1))]),
    (r"\bb(\d)\b", lambda m: "b-" + "zero one two three".split()[int(m.group(1))]),
    (r"\br(\d)\b", lambda m: "r-" + "zero one two three four".split()[int(m.group(1))]),
    (r"\bIR\b", "I R"),
    (r"_", " "),
)


def spoken(text, extra=()):
    for pattern, replacement in (*extra, *_PRONUNCIATIONS):
        text = re.sub(pattern, replacement, text)
    return text


def write_narration(beats, clips, timing_path, audio_path, *, rate, gap, beat_tail,
                    lead_in, end_padding, prepare_clip=None, report_beats=False):
    timeline = []
    t = lead_in
    for beat, sentences in beats:
        start = t
        cues = []
        for index, sentence in enumerate(sentences):
            clip = clips / f"{beat}_{index:02d}.wav"
            if prepare_clip is not None:
                prepare_clip(sentence, clip)
            with wave.open(str(clip)) as audio:
                duration = audio.getnframes() / audio.getframerate()
            cues.append({"t": round(t - start, 3), "dur": round(duration, 3), "clip": clip.name})
            t += duration + gap
        t += beat_tail - gap
        timeline.append({"beat": beat, "start": round(start, 3), "dur": round(t - start, 3), "cues": cues})
        if report_beats:
            print(f"{beat:12s} {t - start:6.2f}s")

    total = t + end_padding
    timing_path.write_text(json.dumps({"total": round(total, 3), "beats": timeline}, indent=1))
    pcm = bytearray(int(total * rate) * 2)
    for beat in timeline:
        for cue in beat["cues"]:
            with wave.open(str(clips / cue["clip"])) as audio:
                data = audio.readframes(audio.getnframes())
            offset = int((beat["start"] + cue["t"]) * rate) * 2
            pcm[offset:offset + len(data)] = data
    with wave.open(str(audio_path), "wb") as audio:
        audio.setnchannels(1)
        audio.setsampwidth(2)
        audio.setframerate(rate)
        audio.writeframes(bytes(pcm))
    print(f"total {total:.1f}s")
