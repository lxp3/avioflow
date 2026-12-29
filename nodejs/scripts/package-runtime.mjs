import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { copyFile, mkdir, mkdtemp, readFile, rm, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = fileURLToPath(new URL("../../", import.meta.url));
const version = (await readFile(join(root, "version.txt"), "utf8")).trim();
const arch = process.argv[2] || process.arch;
const target = process.platform + "-" + arch;
const platform = "@lxp3/" + target;
const name = `avioflow-node-v${version}-${target}.tar.gz`;
const build = join(root, "build-nodejs");
const binary = resolve(process.env.AVIOFLOW_BINDINGS_PATH || join(build, "bin/avioflow.node"));
const dist = join(build, "release");
const stage = await mkdtemp(join(tmpdir(), "avioflow-node-"));
try {
  for (const [pkg, source] of [
    ["avioflow", "nodejs"],
    [platform, "nodejs/npm-packages/" + platform],
  ]) {
    const meta = JSON.parse(await readFile(join(root, source, "package.json"), "utf8"));
    if (meta.name !== pkg || meta.version !== version)
      throw Error(`Expected ${pkg}@${version}, found ${meta.name}@${meta.version}`);
    const dest = join(stage, "node_modules", pkg);
    await mkdir(dest, { recursive: true });
    const { main, type, types, exports, license, engines, os, cpu } = meta;
    await writeFile(
      join(dest, "package.json"),
      JSON.stringify(
        {
          name: pkg,
          version,
          main,
          type,
          types,
          exports,
          license,
          engines,
          os,
          cpu,
        },
        null,
        2,
      ) + "\n",
    );
    for (const file of meta.files) {
      await mkdir(dirname(join(dest, file)), { recursive: true });
      await copyFile(
        file === "avioflow.node" ? binary : join(root, source, file),
        join(dest, file),
      );
    }
  }
  delete process.env.AVIOFLOW_BINDINGS_PATH;
  if (arch !== process.arch) {
    if (process.platform !== "darwin") throw Error("Unsupported cross-build: " + target);
    execFileSync("lipo", [binary, "-verify_arch", arch]);
  } else {
    // Windows keeps the addon locked until the process that loaded it exits.
    execFileSync(process.execPath, [
      "-e",
      `const av = require("avioflow");
       if (!av.AudioDecoder || !av.capabilities("decoders").pcm_s16le)
         throw Error("Invalid Node runtime");`,
    ], { cwd: stage, stdio: "inherit" });
  }
  await mkdir(dist, { recursive: true });
  // Relative paths also work with Windows tar and drive-letter paths.
  execFileSync("tar", ["-czf", name, "-C", join(stage, "node_modules"), "avioflow", "./@lxp3"], {
    cwd: dist,
  });
  const archive = join(dist, name);
  const digest = createHash("sha256")
    .update(await readFile(archive))
    .digest("hex");
  await writeFile(archive + ".sha256", digest + "  " + name + "\n");
  console.log(archive);
} finally {
  await rm(stage, { recursive: true, force: true });
}
