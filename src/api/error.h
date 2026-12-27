#pragma once
#include <avioflow/c_api.h>
#include <stdexcept>
#include <string>
namespace avf {
struct Error : std::runtime_error {
  int status, native;
  Error(int status, const std::string &message, int native = 0)
      : runtime_error(message), status(status), native(native) {}
};
inline void require(bool ok, const char *what,
                    int code = AVF_ERROR_INVALID_ARGUMENT) {
  if (!ok)
    throw Error(code, what);
}

} // namespace avf
