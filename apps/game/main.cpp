#include <cstdlib>
#include <cstring>
#include <cstdio>

#include "platform/sdl_app.hpp"

int main(int argc, char** argv) {
    ws::AppOptions opts;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) {
            opts.max_frames = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--scale") && i + 1 < argc) {
            opts.scale = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--dump") && i + 1 < argc) {
            opts.dump_ppm = argv[++i];
        } else if (!std::strcmp(argv[i], "--level") && i + 1 < argc) {
            opts.level_path = argv[++i];
        } else if (!std::strcmp(argv[i], "--helmet") && i + 1 < argc) {
            opts.helmet = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--diamonds") && i + 1 < argc) {
            opts.diamonds = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--auto-special") && i + 1 < argc) {
            opts.auto_special = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--intro")) {
            opts.intro = true;
        } else if (!std::strcmp(argv[i], "--ending")) {
            opts.ending = true;
        } else if (!std::strcmp(argv[i], "--replay")) {
            opts.use_test_replay = true;
        } else if (!std::strcmp(argv[i], "--fullscreen")) {
            opts.fullscreen = true;
        } else {
            std::fprintf(stderr,
                         "Usage: wildside [--level file.wsl] [--scale N] [--fullscreen] [--frames N] [--intro] [--ending] "
                         "[--replay] [--dump file.ppm] [--helmet N] [--diamonds N] [--auto-special N]\n");
            return 2;
        }
    }
    if (opts.scale < 1) opts.scale = 1;
    return ws::run_app(opts);
}
