"""Read named PCM WAV takes without altering their gain, timing or sample data."""
import json
import math
import re
import struct
import wave
from pathlib import Path

RATE = 16_000
# The linked program also consumes part of this OTA slot. Check its actual size at link time.
MAX_PCM = 4 * 1024 * 1024
TAKE = re.compile(r"[a-z0-9][a-z0-9_-]{0,31}")


def dbfs(amplitude):
    return round(20 * math.log10(amplitude / 32768), 1) if amplitude else None


def read_clip(path, case, remaining):
    try:
        with wave.open(str(path), "rb") as wav:
            if (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) != (RATE, 1, 2):
                raise ValueError("需要 16 kHz 单声道 PCM16 WAV，请用录音页导入转换")
            n = wav.getnframes()
            if not n or n * 2 > remaining:
                raise ValueError("录音为空或累计 PCM 超过 4 MiB 应用槽")
            pcm = wav.readframes(n)
            if len(pcm) != 2 * n:
                raise ValueError("WAV 数据不完整")
    except (wave.Error, EOFError, ValueError) as exc:
        raise ValueError(f"{path.name}: {exc}") from exc
    peak = energy = rails = 0
    for sample, in struct.iter_unpack("<h", pcm):
        peak = max(peak, abs(sample))
        energy += sample * sample
        rails += sample in (-32768, 32767)
    if not peak and (case.wake or case.phrase or case.noise):
        raise ValueError(f"{path.name}: 此场景需要可听信号，录音全部为零")
    if case.name == "expired_window" and n <= 5 * RATE:
        raise ValueError(f"{path.name}: 超时用例必须覆盖 5 秒指令窗口")
    warnings = []
    if case.phrase and peak < 580:  # approximately -35 dBFS
        warnings.append("low_speech_level")
    if rails:
        warnings.append("full_scale_samples")
    if case.name == "silence" and peak >= 580:
        warnings.append("sound_in_silence")
    return pcm, {"peak_dbfs": dbfs(peak), "rms_dbfs": dbfs(math.sqrt(energy / n)),
                 "full_scale_samples": rails, "warnings": warnings}


def recorded_clips(folder, cases):
    scenarios = {c.name: c for c in cases}
    files = sorted(p for p in folder.iterdir() if p.is_file() and p.suffix.lower() == ".wav")
    if not files:
        raise ValueError(f"{folder}: 没有 WAV 录音")
    seen = set()
    remaining = MAX_PCM
    for path in files:
        name = path.stem
        base, sep, take = name.partition("__")
        if base not in scenarios or (sep and not TAKE.fullmatch(take)) or name in seen:
            raise ValueError(f"{path.name}: 请使用唯一的「场景名.wav」或「场景名__样本编号.wav」")
        seen.add(name)
        case = scenarios[base]
        pcm, levels = read_clip(path, case, remaining)
        remaining -= len(pcm)
        yield case, name, pcm, {"scenario": base, "take": take, "levels": levels}


def write_recorder(out, cases, wake):
    template = (Path(__file__).parent / "templates" / "voice_recorder.html").read_text(encoding="utf-8")
    prompts = [{"name": c.name, "phrase": c.phrase, "wake": c.wake, "gap": c.gap_ms,
                "noise": c.noise} for c in cases]
    config = json.dumps({"wake": wake, "cases": prompts}, ensure_ascii=False).replace("<", r"\u003c")
    out.write_text(template.replace("/* RECORDING_SCENARIOS */ null", config), encoding="utf-8")
