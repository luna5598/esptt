"""Build and load the four-node bench and the shared S31 course implementation."""
import ctypes as c
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
BUILD = HERE.parent / "build-pc"

U = c.c_uint32
I = c.c_int32
B = c.c_uint64
WriteChunk = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.c_char_p)


def snapshot(library, now):
    chunks = []

    @WriteChunk
    def append(_ctx, chunk):
        chunks.append(chunk)
        return True

    if not library.bench_snapshot_json(now, append, None):
        raise RuntimeError("Could not serialize device state")
    return json.loads(b"".join(chunks))


def build_library():
    subprocess.run(["cmake", "-S", str(HERE), "-B", str(BUILD),
                    "-DCMAKE_BUILD_TYPE=Release"], check=True, stdout=sys.stderr)
    subprocess.run(["cmake", "--build", str(BUILD), "--config", "Release"],
                   check=True, stdout=sys.stderr)
    return (BUILD / "library-Release.txt").read_text(encoding="utf-8")


def load(library_path=None):
    library = c.CDLL(build_library() if library_path is None else str(library_path))
    signatures = {
        "bench_boot_profile": ([B, c.c_char_p], c.c_bool),
        "bench_init": ([B], c.c_bool), "bench_contact": ([U, c.c_bool], None),
        "bench_attach": ([U, c.c_bool], None), "bench_distance": ([U, U], None),
        "bench_fault": ([U, U], None),
        "bench_branch_lines": ([U, U], None), "bench_upstream_lines": ([U], None),
        "bench_snapshot_json": ([B, WriteChunk, c.c_void_p], c.c_bool),
        "bench_tick": ([U, B, c.c_int, c.c_int], None),
        "mo_dispatch": ([I, B, U, U, B, U], I),
        "mo_phrase_action": ([c.c_char_p], I), "mo_button_action": ([I, U], I),
    }
    for name, (args, result) in signatures.items():
        fn = getattr(library, name)
        fn.argtypes, fn.restype = args, result
    return library
