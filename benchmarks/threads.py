"""Measure independent audio jobs with a fixed total or per-thread load."""
import argparse
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

import avioflow as af


def measure(fn, workers, jobs):
    start = Barrier(workers, timeout=30)

    def worker(index):
        before = af.stats()["pcm_bytes_copied"]
        start.wait()
        begin = time.perf_counter()
        cpu = time.thread_time()
        for i in range(index, jobs, workers):
            fn(i)
        return (begin, time.perf_counter(), time.thread_time() - cpu,
                af.stats()["pcm_bytes_copied"] - before)

    with ThreadPoolExecutor(workers) as pool:
        results = list(pool.map(worker, range(workers)))
    begins, ends, cpus, copies = zip(*results)
    return max(ends) - min(begins), sum(cpus), sum(copies)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jobs", type=int, nargs="?", default=256)
    parser.add_argument("--per-thread", action="store_true")
    parser.add_argument("--input", type=Path, default=(
        Path(__file__).resolve().parents[1] / "public/wavs/zh-s16.wav"))
    args = parser.parse_args()
    if args.jobs <= 0:
        parser.error("jobs must be positive")
    data = args.input.read_bytes()
    audio = af.load_audio(data)
    seconds = audio.frames / audio.sample_rate

    def encode(_):
        with af.AudioEncoder(container="flac") as encoder:
            encoder.write(audio)
        return encoder.bytes()

    with tempfile.TemporaryDirectory() as directory:
        tasks = {
            "file": lambda _: af.AudioDecoder(args.input).read_all(),
            "memory": lambda _: af.AudioDecoder(data).read_all(),
            "encode": encode,
            "convert": lambda _: af.convert_audio(audio, sample_rate=48000),
            "transcode": lambda i: af.transcode_audio(
                args.input, Path(directory) / f"{i}.flac", overwrite=True),
        }
        print("task threads jobs wall_s cpu_s cores audio_s/s speedup copied_bytes")
        for name, fn in tasks.items():
            fn(0)
            for n in (1, 2, 4, 8, 16):
                count = args.jobs * n if args.per_thread else args.jobs
                if n > count:
                    break
                wall, cpu, copied = measure(fn, n, count)
                rate = count / wall
                if n == 1:
                    baseline = rate
                print(name, n, count, f"{wall:.4f} {cpu:.4f} {cpu/wall:.2f}",
                      f"{rate*seconds:.1f} {rate/baseline:.2f}", copied)


if __name__ == "__main__":
    main()
