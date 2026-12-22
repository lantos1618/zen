"""Narration v2 through Gemini TTS with the custom voice.

    GEMINI_API_KEY=... python3 tts2.py          # synthesize missing clips, build timing2.json
"""
import base64
import io
import json
import os
import sys
import time
import urllib.error
import urllib.request
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from narration import spoken, write_narration
from script2 import BEATS

HERE = Path(__file__).parent
CLIPS = HERE / "clips2"
MODEL = "gemini-3.8-flash-tts"
VOICE = "voice_7yisyupe3oe9"
RATE = 24000
GAP = 0.34
BEAT_TAIL = 1.0
LEAD_IN = 0.8


def synth(text, out):
    key = os.environ["GEMINI_API_KEY"]
    body = json.dumps({
        "contents": [{"role": "user", "parts": [{"text": spoken(text)}]}],
        "generationConfig": {"responseModalities": ["AUDIO"],
                             "speechConfig": {"voiceConfig": {"prebuiltVoiceConfig": {"voiceName": VOICE}}}},
    }).encode()
    url = f"https://generativelanguage.googleapis.com/v1beta/models/{MODEL}:generateContent"
    for attempt in range(6):
        req = urllib.request.Request(url, body, {"Content-Type": "application/json", "x-goog-api-key": key})
        try:
            with urllib.request.urlopen(req, timeout=120) as r:
                d = json.load(r)
            part = d["candidates"][0]["content"]["parts"][0]["inlineData"]
            raw = base64.b64decode(part["data"])
            with wave.open(io.BytesIO(raw)) as w:
                assert w.getframerate() == RATE and w.getnchannels() == 1 and w.getsampwidth() == 2
                frames = w.readframes(w.getnframes())
            with wave.open(str(out), "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(frames)
            return
        except (urllib.error.HTTPError, urllib.error.URLError, KeyError, TimeoutError, OSError, __import__("http.client").client.IncompleteRead, AssertionError) as e:
            msg = e.read().decode()[:200] if isinstance(e, urllib.error.HTTPError) else str(e)
            print(f"retry {out.name} {attempt}: {msg}", file=sys.stderr)
            time.sleep(3 * (attempt + 1))
    raise RuntimeError(f"failed {out.name}")


def trim(path):
    """Cut leading/trailing near-silence so gaps are consistent."""
    with wave.open(str(path)) as w:
        data = w.readframes(w.getnframes())
    import array
    a = array.array("h", data)
    thr = 500
    i = 0
    while i < len(a) and abs(a[i]) < thr:
        i += 1
    j = len(a) - 1
    while j > i and abs(a[j]) < thr:
        j -= 1
    pad = int(0.04 * RATE)
    a = a[max(0, i - pad): min(len(a), j + pad)]
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE); w.writeframes(a.tobytes())


def main():
    CLIPS.mkdir(exist_ok=True)
    jobs = []
    for beat, sentences in BEATS:
        for i, s in enumerate(sentences):
            clip = CLIPS / f"{beat}_{i:02d}.wav"
            if not clip.exists() or "--force" in sys.argv:
                jobs.append((s, clip))
    def run(job):
        synth(*job); trim(job[1]); print("ok", job[1].name, flush=True)
    with ThreadPoolExecutor(4) as ex:
        list(ex.map(run, jobs))

    write_narration(BEATS, CLIPS, HERE / "timing2.json", HERE / "narration2.wav",
                    rate=RATE, gap=GAP, beat_tail=BEAT_TAIL, lead_in=LEAD_IN, end_padding=0.8)


if __name__ == "__main__":
    main()
