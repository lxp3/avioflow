from pathlib import Path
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


def test_codec_options(tmp_path):
    src = Path(__file__).resolve().parents[2] / "public/wavs/zh-s16.wav"
    with pytest.raises(av.Error, match="choose an audio codec"):
        av.extract_audio(src, tmp_path / "copy.wav", compression_level=0)
    with pytest.raises(av.Error, match="compression_level"):
        av.AudioEncoder(container="flac", codec_options={"compression_level": "5"})
    if "libopus" not in av.capabilities("encoders") or "ogg" not in av.capabilities("muxers"):
        pytest.skip("requires libopus and Ogg")

    opts = dict(codec="libopus", container="ogg", bit_rate=32000)
    with pytest.raises(av.Error, match="compression_level"):
        av.AudioEncoder(**opts, compression_level=11)
    with pytest.raises(av.Error, match="vbr"):
        av.AudioEncoder(**opts, codec_options={"vbr": "invalid"})

    def encode(**kwargs):
        path = tmp_path / "speech.ogg"
        av.transcode_audio(src, path, **opts, **kwargs, overwrite=True)
        return av.load_audio(path).samples

    default = encode()
    np.testing.assert_array_equal(default, encode(compression_level=10, codec_options={"vbr": "on"}))
    fast = encode(compression_level=5, codec_options={"vbr": "constrained"})
    assert fast.shape == default.shape
    assert not np.array_equal(fast, default)
    assert not np.array_equal(fast, encode(compression_level=5, codec_options={"vbr": "off"}))
