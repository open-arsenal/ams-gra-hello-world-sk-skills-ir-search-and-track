#include <dlfcn.h>

#include <spdlog/spdlog.h>

int main(int argc, char **argv) {
  if (argc != 2) {
    spdlog::error("usage: {} <<ir_mel_library.so>>", argv[0]);
    return 2;
  }

  const char *library_path = argv[1];
  void *handle = dlopen(library_path, RTLD_NOW | RTLD_LOCAL);
  if (handle == nullptr) {
    const char *error = dlerror();
    spdlog::error("failed to dlopen {}: {}", library_path,
                  error == nullptr ? "unknown error" : error);
    return 1;
  }

  static_cast<void>(dlclose(handle));
  spdlog::info("dlopen OK: {}", library_path);
  return 0;
}
