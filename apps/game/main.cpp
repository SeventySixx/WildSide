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
        } else if (!std::strcmp(argv[i], "--lives") && i + 1 < argc) {
            opts.lives = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--diamonds") && i + 1 < argc) {
            opts.diamonds = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--auto-special") && i + 1 < argc) {
            opts.auto_special = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--script") && i + 1 < argc) {
            opts.script = argv[++i];
        } else if (!std::strcmp(argv[i], "--shots") && i + 1 < argc) {
            opts.shots = argv[++i];
        } else if (!std::strcmp(argv[i], "--every") && i + 1 < argc) {
            opts.shots_every = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--menu") && i + 1 < argc) {
            opts.menu = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--play")) {
            opts.play = true;
        } else if (!std::strcmp(argv[i], "--round") && i + 1 < argc) {
            opts.round = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (!std::strcmp(argv[i], "--intro")) {
            opts.intro = true;
        } else if (!std::strcmp(argv[i], "--ending")) {
            opts.ending = true;
        } else if (!std::strcmp(argv[i], "--replay")) {
            opts.use_test_replay = true;
        } else if (!std::strcmp(argv[i], "--fullscreen")) {
            opts.fullscreen = true;
        } else if (!std::strcmp(argv[i], "--at") && i + 2 < argc) {
            opts.at_x = std::atoi(argv[++i]);
            opts.at_y = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--strike") && i + 1 < argc) {
            opts.strike = std::atoi(argv[++i]);
        } else if (!std::strcmp(argv[i], "--widescreen")) {
            opts.widescreen = true;
        } else if (!std::strcmp(argv[i], "--select")) {
            opts.select = true;
        } else if (!std::strcmp(argv[i], "--coop")) {
            opts.coop = true;
        } else if (!std::strcmp(argv[i], "--boxes") && i + 1 < argc) {
            opts.boxes = std::atoi(argv[++i]);
        } else {
            std::fprintf(stderr,
                         "Usage: wildside [--level file.wsl] [--scale N] [--fullscreen] [--frames N] [--intro] [--round N] [--ending] "
                         "[--replay] [--dump file.ppm] [--helmet N] [--diamonds N] [--lives N] [--auto-special N] "
                         "[--script \"buttons count; ...\"] [--shots folder] [--every N] [--play] [--menu TAB] [--coop] [--widescreen] [--at X Y] [--strike TYPE]\n");
            return 2;
        }
    }
    if (opts.scale < 0) opts.scale = 0;
    return ws::run_app(opts);
}
