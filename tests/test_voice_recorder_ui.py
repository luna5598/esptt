"""Exercise a packaged offline recorder in Chromium or Edge and export a probe build fixture."""
import argparse
import json
import math
import os
import struct
import subprocess
import sys
import wave
import zipfile
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def run(kit, work):
    work.mkdir(parents=True, exist_ok=True)
    recordings = work / "saved"
    recordings.mkdir(exist_ok=True)
    tone = work / "stereo.wav"
    with wave.open(str(tone), "wb") as wav:
        wav.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
        wav.writeframes(b"".join(struct.pack("<hh", int(8000*math.sin(i*2*math.pi*440/48000)), 0)
                                 for i in range(48000)))
    args = ["--use-fake-ui-for-media-stream", "--use-fake-device-for-media-stream",
            "--use-file-for-fake-audio-capture=" + str(tone.resolve())]
    executable = os.environ.get("MOBAN_CHROMIUM")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(args=args, executable_path=executable,
                                     channel=None if executable else "msedge")
        page = browser.new_page(permissions=["microphone"])
        errors = []
        page.on("pageerror", lambda error: errors.append(str(error)))
        page.goto((kit / "record.html").resolve().as_uri())
        page.context.set_offline(True)

        def save(name):
            expect(page.locator("#save")).to_be_visible()
            with page.expect_download() as result:
                page.locator("#save").click()
            assert result.value.suggested_filename == name
            path = recordings / name
            result.value.save_as(path)
            with wave.open(str(path), "rb") as w:
                assert (w.getframerate(), w.getnchannels(), w.getsampwidth()) == (16000, 1, 2)
                pcm = [s for s, in struct.iter_unpack("<h", w.readframes(w.getnframes()))]
            assert pcm and max(map(abs, pcm)) > 1000
            return pcm

        page.locator("#take").fill("s01")
        page.locator("#file").set_input_files(str(tone))
        samples = save("temperature__s01.wav")
        assert abs(len(samples) - 16000) < 2 and abs(max(samples) - 4000) < 100
        page.locator("#scenario").select_option("distance")
        expect(page.locator("#preview")).to_be_hidden()
        page.locator("#start").click()
        try:
            expect(page.locator("#status")).to_contain_text("录音中", timeout=20000)
        except AssertionError:
            print("Recorder status:", page.locator("#status").inner_text(), errors,
                  page.evaluate("() => ({recorder: session?.recorder?.state, tracks: session?.stream?.getTracks().length})"))
            raise
        page.wait_for_timeout(1400)  # capture the virtual microphone through the actual audio graph
        page.locator("#stop").click()
        samples = save("distance__s01.wav")
        assert len(samples) > 8000
        assert not errors, errors
        browser.close()
    archive = work / "recorded.zip"
    subprocess.run([sys.executable, str(kit / "make_voice_replay.py"), str(archive),
                    "--recordings", str(recordings)], check=True)
    with zipfile.ZipFile(archive) as z:
        cases = json.loads(z.read("manifest.json"))["cases"]
        assert [(c["name"], c["command"]) for c in cases] == [
            ("distance__s01", 2), ("temperature__s01", 1)]
        z.extractall(work / "suite")  # archive generated directly above from this fixture


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kit", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    run(args.kit, args.work)
