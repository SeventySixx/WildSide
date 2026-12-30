#include <cstdio>
#include <cstring>

#include "platform/setup_app.hpp"

int main(int argc, char** argv) {
    ws::SetupOptions options;
    bool prepare = false;
    for (int i = 1; i < argc; ++i) {
        const bool headless = !std::strcmp(argv[i], "--prepare");  // followed by the ROM
        prepare = prepare || headless;
        std::string* value = headless ? &options.rom
                             : !std::strcmp(argv[i], "--python")      ? &options.python
                             : !std::strcmp(argv[i], "--converter") ? &options.converter
                             : !std::strcmp(argv[i], "--folder")    ? &options.folder
                             : !std::strcmp(argv[i], "--rom")       ? &options.rom
                             : !std::strcmp(argv[i], "--shot")      ? &options.shot
                                                                    : nullptr;
        if (value == nullptr || i + 1 >= argc) {
            std::fprintf(stderr, "Usage: wildside-setup [--rom file] [--folder dir] [--python exe] [--converter py] [--shot png] [--prepare rom]\n");
            return 2;
        }
        *value = argv[++i];
    }
    return prepare ? ws::run_prepare(options) : ws::run_setup(options);
}
