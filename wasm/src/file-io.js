// FFmpeg sees seekable files. The per-node operations keep media bytes out of MEMFS.
export function mountInput(FS, path, blob, stats, report) {
  const node = FS.create(path, 0o444);
  node.usedBytes = blob.size;
  const reader = new FileReaderSync();
  let cache = new Uint8Array(0);
  let start = 0;
  let next = 0;
  let window = 4096;
  const max = 512 * 1024;
  node.stream_ops = {
    ...node.stream_ops,
    read(stream, dest, offset, length, position) {
      if (position >= blob.size || !length) return 0;
      if (position !== next) stats.seeks++;
      let copied = 0;
      while (copied < length && position < blob.size) {
        const end = start + cache.length;
        if (position < start || position >= end) {
          // Sparse MP4 samples need small reads. Grow only on sequential access.
          window =
            position >= end && position - end < 4096
              ? Math.min(max, window * 2)
              : 4096;
          const size = Math.min(max, Math.max(window, length - copied));
          start = position;
          cache = new Uint8Array(
            reader.readAsArrayBuffer(blob.slice(start, start + size)),
          );
          if (!cache.length) throw new Error("Unexpected end of file");
          stats.bytesRead += cache.length;
          stats.readCalls++;
          report();
        }
        const index = position - start;
        const count = Math.min(length - copied, cache.length - index);
        dest.set(cache.subarray(index, index + count), offset + copied);
        copied += count;
        position += count;
      }
      next = position;
      return copied;
    },
  };
}

export function mountOutput(FS, path, file, stats) {
  const node = FS.create(path);
  node.stream_ops = {
    ...node.stream_ops,
    write(stream, data, offset, length, position) {
      let written = 0;
      while (written < length) {
        const n = file.write(data.subarray(offset + written, offset + length), {
          at: position + written,
        });
        if (!n) throw new Error("Could not write output file");
        written += n;
        stats.bytesWritten += n;
      }
      node.usedBytes = Math.max(node.usedBytes, position + written);
      return written;
    },
  };
}
