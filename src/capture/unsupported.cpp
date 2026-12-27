#include "source.h"
namespace avf {
std::unique_ptr<CaptureSource> open_capture(const AvfCaptureOptions &) {
  throw Error(AVF_ERROR_UNSUPPORTED,
              "native audio capture requires Windows or macOS");
}
void capture_devices(AvfCaptureVisitor, void *) {
  throw Error(AVF_ERROR_UNSUPPORTED,
              "native audio capture requires Windows or macOS");
}
} // namespace avf
