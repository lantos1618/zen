"""Make one audio clip per sentence, then lay them out on one timeline.

Default engine is macOS `say` (a scratch voice). Drop replacement clips into
clips/ with the same names (beat_NN.wav, 48 kHz mono 16-bit) and rerun with
--no-synth to rebuild timing.json and narration.wav around them.
"""
import subprocess
import sys
from pathlib import Path

from narration import spoken, write_narration
from script import BEATS

HERE = Path(__file__).parent
CLIPS = HERE / "clips"
RATE = 48000
GAP = 0.32        # silence between sentences
BEAT_TAIL = 0.9   # breathing room at the end of each beat
LEAD_IN = 0.8
EXTRA_PRONUNCIATIONS = (
    (r"\bsema\.cpp\b", "sema dot C P P"),
    (r"\bAST\b", "A S T"),
    (r"\bBodyChecker\b", "Body Checker"),
    (r"\bsema\b", "seema"),
)


def synth(text: str, out: Path) -> None:
    aiff = out.with_suffix(".aiff")
    subprocess.run(["say", "-v", "Samantha", "-r", "178", "-o", str(aiff),
                    spoken(text, EXTRA_PRONUNCIATIONS)], check=True)
    subprocess.run(["afconvert", "-f", "WAVE", "-d", f"LEI16@{RATE}", "-c", "1", str(aiff), str(out)], check=True)
    aiff.unlink()


def main() -> None:
    synth_audio = "--no-synth" not in sys.argv
    CLIPS.mkdir(exist_ok=True)

    def prepare_clip(sentence, clip):
        if synth_audio or not clip.exists():
            synth(sentence, clip)

    write_narration(BEATS, CLIPS, HERE / "timing.json", HERE / "narration.wav",
                    rate=RATE, gap=GAP, beat_tail=BEAT_TAIL, lead_in=LEAD_IN,
                    end_padding=0.6, prepare_clip=prepare_clip, report_beats=True)


if __name__ == "__main__":
    main()
