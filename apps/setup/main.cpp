#include <cstdio>
#include <cstring>

#include "platform/setup_app.hpp"

int main(int argc, char** argv) {
    ws::SetupOptions options;
    for (int i = 1; i < argc; ++i) {
        std::string* value = !std::strcmp(argv[i], "--python")      ? &options.python
                             : !std::strcmp(argv[i], "--converter") ? &options.converter
                             : !std::strcmp(argv[i], "--folder")    ? &options.folder
                             : !std::strcmp(argv[i], "--rom")       ? &options.rom
                             : !std::strcmp(argv[i], "--shot")      ? &options.shot
                                                                    : nullptr;
        if (value == nullptr || i + 1 >= argc) {
            std::fprintf(stderr, "Usage: wildside-setup [--rom file] [--folder dir] [--python exe] [--converter py] [--shot png]\n");
            return 2;
        }
        *value = argv[++i];
    }
    return ws::run_setup(options);
}
