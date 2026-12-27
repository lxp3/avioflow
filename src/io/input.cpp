#include "input.h"
namespace avf {
static int read_bytes(void *user, uint8_t *dst, int size) noexcept {
  auto &in = *static_cast<ByteInput *>(user);
  if (!in.available())
    return in.push && !in.closed ? AVERROR(EAGAIN) : AVERROR_EOF;
  auto n = std::min(size_t(size), in.available());
  std::memcpy(dst, in.data() + in.pos, n);
  in.pos += n;
  return int(n);
}
static int64_t seek_bytes(void *user, int64_t offset, int whence) noexcept {
  auto &in = *static_cast<ByteInput *>(user);
  whence &= ~AVSEEK_FORCE;
  if (whence == AVSEEK_SIZE)
    return in.length;
  int64_t base = whence == SEEK_SET   ? 0
                 : whence == SEEK_CUR ? int64_t(in.pos)
                 : whence == SEEK_END ? int64_t(in.length)
                                      : -1;
  if (base < 0 || offset < -base || offset > int64_t(in.length) - base)
    return AVERROR(EINVAL);
  in.pos = base + offset;
  return in.pos;
}
ByteInput::~ByteInput() {
  if (io) {
    av_freep(&io->buffer);
    avio_context_free(&io);
  }
}
void ByteInput::attach(AVFormatContext &ctx) {
  require(!io, "input already attached", AVF_ERROR_INVALID_STATE);
  constexpr int capacity = 32768;
  auto *buf = static_cast<uint8_t *>(allocated(av_malloc(capacity)));
  io = avio_alloc_context(buf, capacity, 0, this, read_bytes, nullptr,
                          push ? nullptr : seek_bytes);
  if (!io) {
    av_free(buf);
    throw std::bad_alloc();
  }
  ctx.pb = io;
  ctx.flags |= AVFMT_FLAG_CUSTOM_IO;
}
void ByteInput::compact() {
  if (pos >= 65536 && pos >= length / 2) {
    bytes.erase(bytes.begin(), bytes.begin() + pos);
    length -= pos;
    pos = 0;
  }
}
void ByteInput::feed(const uint8_t *src, size_t n) {
  require(push && !closed, "input is not writable", AVF_ERROR_INVALID_STATE);
  require(n <= PTRDIFF_MAX && (!n || src), "invalid input");
  compact();
  if (n)
    bytes.insert(bytes.end(), src, src + n);
  length = bytes.size();
}
} // namespace avf
