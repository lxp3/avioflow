import shutil
import subprocess

import numpy as np
import pytest
import avioflow as av


def test_save(tmp_path):
    src = np.arange(6400, dtype=np.int16).reshape(-1, 2)
    path = tmp_path / "out.wav"
    av.save_audio(path, src, 16000)
    with pytest.raises(av.Error):
        av.save_audio(path, src, 16000)
    av.save_audio(path, av.Audio(src, 16000), overwrite=True)
    av.transcode_audio(path, tmp_path / "out.flac")
    decoder = av.AudioDecoder(tmp_path / "out.flac")
    with av.AudioEncoder() as encoder:
        for frame in decoder:
            encoder.write(frame)
    np.testing.assert_array_equal(av.load_audio(encoder.bytes()).samples, src)


@pytest.mark.skipif(not shutil.which("ffmpeg"), reason="requires ffmpeg")
def test_tracks(tmp_path):
    if not {"ipod", "mp4", "matroska"}.issubset(av.capabilities("muxers")):
        pytest.skip("FFmpeg SDK lacks video muxers")
    video, audio, replace, append = [tmp_path / name for name in
                                     ("v.mp4", "a.m4a", "r.mp4", "a.mkv")]
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=size=96x64",
                    "-f", "lavfi", "-i", "anullsrc", "-t", "1", "-c:v", "mpeg4",
                    "-c:a", "aac", str(video)], check=True)
    av.extract_audio(video, audio)
    av.replace_audio(video, audio, replace, codec="aac")
    av.append_audio(video, audio, append)
    for path, count in ((audio, 1), (replace, 2), (append, 3)):
        assert len(av.probe(path)["streams"]) == count
