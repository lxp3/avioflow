import { test } from "node:test";
import assert from "node:assert/strict";
import { spawnSync, execFileSync } from "node:child_process";
import { createAvioflow } from "avioflow-wasm";

test(
  "copy video and extract, replace, append audio",
  { skip: !!spawnSync("ffmpeg", ["-version"]).error },
  async () => {
    const av = await createAvioflow();
    const input = execFileSync("ffmpeg", [
      "-v",
      "error",
      "-f",
      "lavfi",
      "-i",
      "color=size=96x64",
      "-f",
      "lavfi",
      "-i",
      "anullsrc",
      "-t",
      "1",
      "-c:v",
      "mpeg4",
      "-c:a",
      "aac",
      "-f",
      "mp4",
      "-movflags",
      "frag_keyframe+empty_moov",
      "pipe:1",
    ]);
    av.FS.writeFile("/video.mp4", input);
    av.extractAudio("/video.mp4", "/audio.m4a");
    av.replaceAudio("/video.mp4", "/audio.m4a", "/replaced.mp4", {
      codec: "aac",
    });
    av.appendAudio("/video.mp4", "/audio.m4a", "/appended.mkv");
    assert.equal(av.probe("/audio.m4a").streams[0].codec, "aac");
    for (const [path, count] of [
      ["/replaced.mp4", 2],
      ["/appended.mkv", 3],
    ]) {
      const { streams } = av.probe(path);
      assert.equal(streams.length, count);
      assert.equal(streams.find((s) => s.mediaType === "video").codec, "mpeg4");
    }
  },
);
