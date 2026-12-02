"""Build the S31 offline-voice probe corpus from Mandarin synthesis or recorded WAVs."""
import argparse
import hashlib
import json
import math
import random
import struct
import subprocess
import tempfile
import wave
import zipfile
from dataclasses import asdict, dataclass
from functools import lru_cache
from pathlib import Path

from voice_recordings import RATE, recorded_clips, write_recorder

WAKE = "嗨，乐鑫"


@dataclass(frozen=True)
class Case:
    name: str
    wake: bool
    phrase: str
    command: int = 0
    initial: str = "idle"
    slot: int | None = None
    phase: str = "idle"
    gap_ms: int = 500
    noise: bool = False


CASES = (
    Case("temperature", True, "开始测温", 1, slot=0, phase="running"),
    Case("distance", True, "开始测距", 2, slot=2, phase="running"),
    Case("resume", True, "继续记录", 3, "waiting", 2, "running"),
    Case("stop", True, "停止记录", 4, "running", 2, "stopped"),
    Case("temperature_with_noise", True, "开始测温", 1, slot=0, phase="running", noise=True),
    Case("similar_start", True, "开始测量"),
    Case("similar_resume", True, "继续计数"),
    Case("no_wake", False, "开始测距"),
    Case("expired_window", True, "开始测距", gap_ms=6500),
    Case("fan_noise", False, "", noise=True),
    Case("silence", False, ""),
)


def silence(ms):
    return [0] * (RATE * ms // 1000)


@lru_cache(maxsize=None)
def speech(text):
    with tempfile.TemporaryDirectory() as folder:
        wav = Path(folder) / "speech.wav"
        subprocess.run(["espeak-ng", "-v", "cmn", "-s", "150", "-w", str(wav), text], check=True)
        with wave.open(str(wav), "rb") as stream:
            if stream.getsampwidth() != 2 or stream.getnchannels() != 1:
                raise ValueError("expected 16-bit mono speech")
            rate = stream.getframerate()
            samples = [s for s, in struct.iter_unpack("<h", stream.readframes(stream.getnframes()))]
    if not samples or max(map(abs, samples)) < 256:
        raise ValueError(f"empty synthesized speech for {text}")
    result = []
    for i in range(len(samples) * RATE // rate):
        j, frac = divmod(i * rate, RATE)
        following = samples[min(j + 1, len(samples) - 1)]
        result.append((samples[j] * (RATE - frac) + following * frac) // RATE)
    return result


def render(case):
    pcm = silence(400)
    if case.wake:
        pcm += speech(WAKE) + silence(case.gap_ms)
    if case.phrase:
        pcm += speech(case.phrase)
    pcm += silence(400 if case.phrase else 2600)
    if case.noise:
        rng = random.Random(31)
        filtered = 0.0
        for i, sample in enumerate(pcm):
            filtered = 0.85 * filtered + 0.15 * rng.uniform(-1500, 1500)
            hum = 280 * math.sin(2 * math.pi * 100 * i / RATE)
            pcm[i] = max(-32768, min(32767, sample + round(filtered + hum)))
    return struct.pack(f"<{len(pcm)}h", *pcm)


def write_suite(out, source, clips):
    audio = out / "audio"
    audio.mkdir(parents=True, exist_ok=True)
    manifest = {"rate": RATE, **source, "wake_phrase": WAKE, "tail_ms": 6000, "cases": []}
    rows = []
    with (out / "suite.pcm").open("wb") as packed:
        for case, name, raw, extra in clips:
            offset = packed.tell()
            packed.write(raw)
            with wave.open(str(audio / f"{name}.wav"), "wb") as wav:
                wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
                wav.writeframes(raw)
            manifest["cases"].append(dict(asdict(case), name=name, **extra, samples=len(raw) // 2,
                                          pcm_sha256=hashlib.sha256(raw).hexdigest()))
            rows.append(f'    {{"{name}", {offset}u, {len(raw)}u, REPLAY_{case.initial.upper()}}},')
            if extra.get("levels", {}).get("warnings"):
                print(name, ", ".join(extra["levels"]["warnings"]))
    data = (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode()
    (out / "manifest.json").write_bytes(data)
    digest = hashlib.sha256(data).hexdigest()
    (out / "cases.inc").write_text(f'#define REPLAY_DIGEST "{digest}"\n'
                                   'static const replay_case cases[] = {\n' + "\n".join(rows) + '\n};\n')
    print(f"{len(rows)} cases, {(out / 'suite.pcm').stat().st_size} PCM bytes, manifest {digest}")


def generate(out):
    version = subprocess.check_output(["espeak-ng", "--version"], text=True).split("  Data")[0].strip()
    source = {"source": "synthetic", "synth": version, "voice": "cmn", "speed": 150}
    write_suite(out, source, ((case, case.name, render(case), {}) for case in CASES))


def pack_recordings(archive, folder):
    if archive.suffix.lower() != ".zip":
        raise ValueError("录音回放包输出需使用 .zip 扩展名")
    archive.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=archive.parent) as temp:
        out = Path(temp) / "suite"
        write_suite(out, {"source": "recordings"}, recorded_clips(folder, CASES))
        staged = Path(temp) / "batch.zip"
        with zipfile.ZipFile(staged, "w", compression=zipfile.ZIP_DEFLATED) as package:
            for path in sorted(out.rglob("*")):
                if path.is_file():
                    package.write(path, path.relative_to(out))
        staged.replace(archive)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path, help="synthetic suite directory, recorded ZIP or recorder HTML")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--recordings", type=Path, metavar="DIR", help="pack named mono 16 kHz PCM16 WAVs")
    mode.add_argument("--recorder", action="store_true", help="generate an offline recorder page")
    args = parser.parse_args()
    try:
        if args.recorder:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            write_recorder(args.out, CASES, WAKE)
        elif args.recordings is not None:
            pack_recordings(args.out, args.recordings)
        else:
            generate(args.out)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(2, f"{exc}\n")
