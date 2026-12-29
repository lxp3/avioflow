const { app } = require("electron");
const { Worker } = require("node:worker_threads");
const path = require("node:path");
const assert = require("node:assert/strict");
app
  .whenReady()
  .then(async () => {
    const file = path.resolve(__dirname, "../../public/wavs/zh-s16.wav");
    const av = require("avioflow");
    assert.equal(av.loadAudio(file).frames, 89472);
    const w = new Worker(
      "const a=require(" +
        JSON.stringify(require.resolve("avioflow")) +
        "); if(a.loadAudio(" +
        JSON.stringify(file) +
        ").frames!==89472)throw Error('worker')",
      { eval: true },
    );
    await new Promise((ok, fail) => {
      w.on("error", fail);
      w.on("exit", (code) =>
        code ? fail(Error("worker exit " + code)) : ok(),
      );
    });
    console.log(
      "Electron",
      process.versions.electron,
      "NAPI",
      process.versions.napi,
      "passed",
    );
    app.exit(0);
  })
  .catch((e) => {
    console.error(e);
    app.exit(1);
  });
