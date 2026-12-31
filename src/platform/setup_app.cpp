#include "platform/setup_app.hpp"

#include <cstddef>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <vector>

#include "platform/folders.hpp"
#include "render/framebuffer.hpp"
#include "render/menu_font.hpp"
#include "setup/rom_archive.hpp"

namespace ws {

namespace {

namespace fs = std::filesystem;

constexpr int kWidth = 800, kHeight = 640;
constexpr int kBoxLeft = 60, kBoxTop = 168, kBoxWidth = 680, kBoxHeight = 310;
constexpr int kPlayLeft = 290, kPlayTop = 500, kPlayWidth = 220, kPlayHeight = 52;
constexpr int kBarLeft = 120, kBarTop = 438, kBarWidth = 560, kBarHeight = 18;

// Every phrase stays at least this long, and changes only once the bar has moved on. The bar takes at least the time
// of so many phrases, however fast the conversion is.
constexpr Uint64 kPhraseMs = 5000;
constexpr int kLeastPhrases = 4;

constexpr const char* kPhrases[] = {
    "BLOWING THE DUST OFF THE CARTRIDGE...",
    "PUTTING THE HELMETS ON THE RIGHT WAY UP...",
    "TEACHING THE DINOSAURS TO WAIT THEIR TURN...",
    "COUNTING DIAMONDS. THEN COUNTING THEM AGAIN...",
    "POLISHING THE PRIZE BLOCKS...",
    "ASKING THE HOCKEY MASK TO STOP STARING...",
    "SHARPENING THE SAMURAI SWORD...",
    "OILING THE SKATEBOARD WHEELS...",
    "CHARGING THE RHINO. STAND WELL CLEAR...",
    "REMINDING THE SPIKES TO STAY POINTY...",
    "HIDING WARP DOORS WHERE YOU WON'T LOOK...",
    "WARMING UP THE FM SYNTHESIZER...",
};
constexpr int kPhraseCount = static_cast<int>(std::size(kPhrases));

constexpr const char* kSmallPrint[] = {
    "WILDSIDE IS A FAN PROJECT TO PRESERVE A MEGA DRIVE CLASSIC.",
    "IT IS NOT AFFILIATED WITH, APPROVED OR SUPPORTED BY SEGA OR",
    "ANY OTHER RIGHTS HOLDER. IT CONTAINS NO GAME DATA: YOU NEED",
    "A DUMP OF YOUR OWN CARTRIDGE.",
};

enum Colour : uint8_t {
    kNone, kPanel, kPanelLight, kEdge, kEdgeDark, kBright, kText, kDim, kShadow, kMiddle, kShell, kShellLight, kShellDark,
    kLabel, kRed, kMuted,
    kSky = 16  // 32 bands of the background
};
struct Tint {
    uint8_t r, g, b;
};
constexpr std::array<Tint, 16> kColours{{{0, 0, 0}, {8, 30, 38}, {14, 48, 58}, {24, 214, 220}, {12, 104, 116},
                                        {232, 255, 255}, {150, 236, 238}, {96, 160, 168}, {2, 10, 14}, {70, 200, 206},
                                        {44, 46, 54}, {82, 86, 98}, {22, 23, 28}, {10, 26, 40}, {255, 120, 110},
                                        {90, 110, 116}}};

Tint colour_of(uint8_t index) {
    if (index < kSky) return kColours[index];
    const int band = std::min<int>(index - kSky, 31);
    return {static_cast<uint8_t>(10 + band / 8), static_cast<uint8_t>(14 + band), static_cast<uint8_t>(40 - band / 2)};
}

constexpr MenuInk kBig{kBright, kText, kEdge, kShadow}, kPlain{kBright, kText, kEdge, kShadow},
    kFaint{kText, kDim, kEdgeDark, kShadow}, kBad{kBright, kRed, kRed, kShadow}, kOff{kMuted, kMuted, kShellLight, 0};

void text_at(Framebuffer& fb, int centre, int y, const char* text, const MenuInk& ink) {
    draw_menu_text(fb, centre - menu_text_width(text) / 2, y, text, ink);
}

// The same lettering with every pixel doubled.
void big_text_at(Framebuffer& fb, int centre, int y, const char* text, const MenuInk& ink) {
    Framebuffer small(menu_text_width(text) + 4, kMenuTextHeight + 4);
    small.clear(kNone);
    draw_menu_text(small, 0, 0, text, ink);
    const int left = centre - menu_text_width(text);
    for (int sy = 0; sy < small.height(); ++sy)
        for (int sx = 0; sx < small.width(); ++sx) {
            const uint8_t c = small.pixels()[static_cast<size_t>(sy * small.width() + sx)];
            if (c != kNone) fb.fill_rect(left + 2 * sx, y + 2 * sy, 2, 2, c);
        }
}

// A box with its corners cut, as the menu's.
void panel(Framebuffer& fb, int x, int y, int w, int h, uint8_t fill, uint8_t edge) {
    fb.fill_rect(x + 4, y, w - 8, h, edge);
    fb.fill_rect(x, y + 4, w, h - 8, edge);
    fb.fill_rect(x + 2, y + 2, w - 4, h - 4, edge);
    fb.fill_rect(x + 4, y + 4, w - 8, h - 8, fill);
}

void backdrop(Framebuffer& fb) {
    for (int band = 0; band < 32; ++band) fb.fill_rect(0, band * 20, kWidth, 20, static_cast<uint8_t>(kSky + band));
    // scattered pixel squares, as round the logo
    for (int i = 0; i < 46; ++i) {
        const int x = (i * 193 + 37) % kWidth, y = (i * 131 + 11) % kHeight, side = 4 + 3 * (i % 3);
        fb.fill_rect(x, y, side, side, i % 4 == 0 ? kEdgeDark : kPanelLight);
    }
}

// A sixteen-bit cartridge seen from the front: the shell with its shoulders and grips, and the label (the logo is laid
// on it afterwards).
constexpr int kCartLeft = 300, kCartTop = 186, kCartWidth = 200, kCartHeight = 138;
constexpr int kLabelLeft = kCartLeft + 30, kLabelTop = kCartTop + 18, kLabelWidth = 140, kLabelHeight = 82;

void cartridge(Framebuffer& fb, int lift) {
    const int x = kCartLeft, y = kCartTop - lift;
    fb.fill_rect(x + 24, y, kCartWidth - 48, 6, kShellLight);
    fb.fill_rect(x + 12, y + 4, kCartWidth - 24, 8, kShellLight);
    fb.fill_rect(x, y + 10, kCartWidth, kCartHeight - 24, kShell);
    fb.fill_rect(x, y + 10, 3, kCartHeight - 24, kShellLight);
    fb.fill_rect(x + kCartWidth - 3, y + 10, 3, kCartHeight - 24, kShellDark);
    fb.fill_rect(x + 8, y + kCartHeight - 14, kCartWidth - 16, 14, kShellDark);  // where it goes into the console
    for (int i = 0; i < 24; ++i) fb.fill_rect(x + 30 + i * 6, y + kCartHeight - 10, 3, 10, kMiddle);
    for (int i = 0; i < 6; ++i) {  // grips
        fb.fill_rect(x + 7, y + 34 + i * 10, 16, 4, kShellDark);
        fb.fill_rect(x + kCartWidth - 23, y + 34 + i * 10, 16, 4, kShellDark);
    }
    panel(fb, kLabelLeft - 4, kLabelTop - 4 - lift, kLabelWidth + 8, kLabelHeight + 8, kLabel, kEdge);
    fb.fill_rect(kLabelLeft, kLabelTop - lift + kLabelHeight - 20, kLabelWidth, 20, kEdge);
    text_at(fb, x + kCartWidth / 2, kLabelTop - lift + kLabelHeight - 17, "16-BIT", MenuInk{kShadow, kShadow, kShadow, 0});
}

enum class State { kIdle, kWorking, kDone, kFailed };

struct Setup {
    fs::path home, python, converter;
    State state = State::kIdle;
    std::string problem;
    SDL_Process* process = nullptr;
    std::string output;  // of the converter, not yet read as lines
    float real = 0;      // how far the conversion is
    float marked = 0;    // where the bar was when the phrase came up
    bool converted = false;
    Uint64 started = 0, phrase_since = 0;
    int shown = 1, first = 0;  // phrases shown so far, and which came first
    bool installed = false;    // there is a game to play
    bool outdated = false;     // it was converted by an older version
    bool wrong_rom = false;    // the last file given was not the one needed
};

fs::path utf8_path(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }
std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path data_of(const Setup& s) { return s.home / "data"; }
fs::path fresh_of(const Setup& s) { return s.home / "data.new"; }

void fail(Setup& s, const std::string& why) {
    s.state = State::kFailed;
    s.problem = why;
    std::error_code ignored;
    fs::remove_all(fresh_of(s), ignored);
}

// Unpacks the ROM into the folder being made and starts the converter on it.
void start(Setup& s, const std::string& file) {
    if (s.state == State::kWorking) return;
    const RomFile rom = read_rom(utf8_path(file));
    s.wrong_rom = rom.data.empty();
    if (rom.data.empty()) return fail(s, rom.problem);
    std::error_code error;
    fs::remove_all(fresh_of(s), error);
    fs::create_directories(fresh_of(s), error);
    const std::string dump = utf8(fresh_of(s) / "cartridge.tmp");
    if (error || !SDL_SaveFile(dump.c_str(), rom.data.data(), rom.data.size()))
        return fail(s, "CANNOT WRITE HERE: MOVE THE FOLDER SOMEWHERE ELSE");
    const std::string python = utf8(s.python), converter = utf8(s.converter), out = utf8(fresh_of(s));
    const char* args[] = {python.c_str(), "-I",    "-B",        "-u",       converter.c_str(), dump.c_str(),
                          "--out",        out.c_str(), "--verify", "--progress", nullptr};
    const SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    s.process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (s.process == nullptr) return fail(s, "THE CONVERTER CANNOT BE STARTED");
    s.state = State::kWorking;
    s.output.clear();
    s.problem.clear();
    s.real = s.marked = 0;
    s.converted = false;
    s.started = s.phrase_since = SDL_GetTicks();
    s.shown = 1;
    s.first = static_cast<int>(s.started % static_cast<Uint64>(kPhraseCount));
}

// What the bar shows: no further than the conversion is, nor than the least time allows.
float bar_share(const Setup& s) {
    const float timed = static_cast<float>(SDL_GetTicks() - s.started) / static_cast<float>(kPhraseMs * kLeastPhrases);
    return std::clamp(std::min(timed, s.real), 0.0F, 1.0F);
}

// Takes what the converter has said, and its end when it has come.
void read_converter(Setup& s) {
    if (s.process != nullptr) {
        SDL_IOStream* out = SDL_GetProcessOutput(s.process);
        std::array<char, 1024> block{};
        for (size_t got = 0; out != nullptr && (got = SDL_ReadIO(out, block.data(), block.size())) > 0;)
            s.output.append(block.data(), got);
        for (size_t end; (end = s.output.find('\n')) != std::string::npos; s.output.erase(0, end + 1)) {
            std::istringstream line(s.output.substr(0, end));
            std::string word;
            int step = 0, steps = 0;
            if (line >> word && word == "PROGRESS" && line >> step >> steps && steps > 0)
                s.real = static_cast<float>(step) / static_cast<float>(steps);
            else
                std::fprintf(stderr, "%s\n", s.output.substr(0, end).c_str());
        }
        int code = 0;
        if (SDL_WaitProcess(s.process, false, &code)) {
            SDL_DestroyProcess(s.process);
            s.process = nullptr;
            if (code == 3) {
                s.wrong_rom = true;
                return fail(s, "THIS IS NOT THE ROM THE GAME NEEDS (USA / EUROPE)");
            }
            if (code != 0) return fail(s, "THE CONVERSION FAILED");
            s.converted = true;
            s.real = 1;
        }
    }
}

void put_in_place(Setup& s) {
    // the new files take the old ones' place in one go
    std::error_code error;
    fs::remove(fresh_of(s) / "cartridge.tmp", error);
    fs::remove_all(data_of(s), error);
    fs::rename(fresh_of(s), data_of(s), error);
    if (error) return fail(s, "THE NEW FILES CANNOT BE PUT IN PLACE: IS THE GAME RUNNING?");
    s.state = State::kDone;
    s.installed = true;
    s.outdated = false;
}

void follow(Setup& s) {
    if (s.state != State::kWorking) return;
    read_converter(s);
    if (s.state != State::kWorking) return;
    const Uint64 now = SDL_GetTicks();
    if (now - s.phrase_since < kPhraseMs) return;
    const float share = bar_share(s);
    if (!s.converted || share < 1.0F) {
        if (share > s.marked) {
            s.marked = share;
            s.phrase_since = now;
            ++s.shown;
        }
        return;
    }
    put_in_place(s);
}

bool inside(float x, float y, int left, int top, int width, int height) {
    return x >= static_cast<float>(left) && x < static_cast<float>(left + width) && y >= static_cast<float>(top) &&
           y < static_cast<float>(top + height);
}

void draw(Framebuffer& fb, const Setup& s, bool hover_box, bool hover_play) {
    backdrop(fb);
    draw_menu_text(fb, kBoxLeft, kBoxTop - 20, "(c) 2026 SeventySixx", kFaint);
    const char* version = "v" WS_VERSION;
    draw_menu_text(fb, kBoxLeft + kBoxWidth - menu_text_width(version), kBoxTop - 20, version, kFaint);
    panel(fb, kBoxLeft, kBoxTop, kBoxWidth, kBoxHeight, kPanel, hover_box ? kBright : kEdge);
    const bool working = s.state == State::kWorking;
    cartridge(fb, working ? static_cast<int>(SDL_GetTicks() / 400 % 2) * 3 : 0);
    const int middle = kWidth / 2;
    if (working) {
        const float share = bar_share(s);
        big_text_at(fb, middle, 340, "INSTALLING", kBig);
        text_at(fb, middle, 394, kPhrases[(s.first + s.shown - 1) % kPhraseCount], kPlain);
        panel(fb, kBarLeft - 4, kBarTop - 4, kBarWidth + 8, kBarHeight + 8, kShadow, kEdgeDark);
        fb.fill_rect(kBarLeft, kBarTop, static_cast<int>(share * kBarWidth), kBarHeight, kEdge);
        char percent[8];
        std::snprintf(percent, sizeof percent, "%d%%", static_cast<int>(share * 100));
        text_at(fb, middle, kBarTop + 2, percent, kPlain);
    } else if (s.state == State::kDone) {
        big_text_at(fb, middle, 348, "READY TO PLAY!", kBig);
        text_at(fb, middle, 400, "PRESS PLAY, OR ENTER", kPlain);
        text_at(fb, middle, 436, "DROP A ROM HERE TO INSTALL AGAIN", kFaint);
    } else {
        big_text_at(fb, middle, 340, "DRAG YOUR ROM HERE", kBig);
        text_at(fb, middle, 388, "OR CLICK TO BROWSE FOR THE FILE", kPlain);
        if (s.state == State::kFailed)
            text_at(fb, middle, 414, s.problem.c_str(), kBad);
        else if (s.outdated)
            text_at(fb, middle, 414, "THE GAME WAS UPDATED: DROP YOUR ROM AGAIN", kBad);
        else if (s.installed)
            text_at(fb, middle, 414, "ALREADY INSTALLED: PRESS PLAY, OR DROP A ROM AGAIN", kFaint);
        text_at(fb, middle, 438, "KID CHAMELEON, USA / EUROPE", kFaint);
        text_at(fb, middle, 456, "MD  BIN  GEN  ZIP  RAR  7Z  TAR.GZ", kFaint);
    }
    const bool can_play = s.installed && !working;
    panel(fb, kPlayLeft, kPlayTop, kPlayWidth, kPlayHeight, can_play && hover_play ? kPanelLight : kPanel,
          !can_play ? kShellDark : hover_play ? kBright : kEdge);
    big_text_at(fb, middle, kPlayTop + 12, "PLAY", can_play ? kBig : kOff);
    for (int i = 0; i < static_cast<int>(std::size(kSmallPrint)); ++i)
        text_at(fb, middle, 564 + 18 * i, kSmallPrint[i], kFaint);
}

struct Chosen {  // the file dialog answers on a thread of its own
    SDL_Mutex* lock = SDL_CreateMutex();
    std::string file;
    bool closed = false;
};

void SDLCALL chosen(void* data, const char* const* files, int) {
    Chosen& answer = *static_cast<Chosen*>(data);
    SDL_LockMutex(answer.lock);
    if (files != nullptr && files[0] != nullptr) answer.file = files[0];
    answer.closed = true;
    SDL_UnlockMutex(answer.lock);
}

bool play(const Setup& s, SDL_Window* window) {
    const std::string game = program_path("wildside");
    const std::string level = utf8(data_of(s) / "level_00.wsl");
    const char* args[] = {game.c_str(), "--level", level.c_str(), nullptr};
#ifndef _WIN32
    SDL_HideWindow(window);  // the installer waits for the game to end, out of sight
#else
    static_cast<void>(window);
#endif
    return start_program(args);
}

Setup setup_of(const SetupOptions& options) {
    const std::string own = program_folder();
    Setup setup;
    setup.home = utf8_path(options.folder.empty() ? install_folder() : options.folder);
#ifdef _WIN32
    setup.python = utf8_path(options.python.empty() ? own + "python/pythonw.exe" : options.python);
#else
    const std::string shipped = own + "python/bin/python3";  // or else the system's
    setup.python = utf8_path(!options.python.empty()                    ? options.python
                             : SDL_GetPathInfo(shipped.c_str(), nullptr) ? shipped
                                                                         : std::string("python3"));
#endif
    setup.converter = utf8_path(options.converter.empty() ? own + "converter/convert_levels.py" : options.converter);
    return setup;
}

}  // namespace

int run_prepare(const SetupOptions& options) {
    const auto say = [](float share, const char* what) {
        std::printf("progress %.2f %s\n", static_cast<double>(share), what);
        std::fflush(stdout);
    };
    Setup setup = setup_of(options);
    say(0.0F, "Reading your cartridge");
    start(setup, options.rom);
    float said = 0;
    while (setup.state == State::kWorking && !setup.converted) {
        read_converter(setup);
        if (setup.real >= said + 0.01F && setup.real < 1.0F) say(said = setup.real, "Converting your ROM");
        SDL_Delay(50);
    }
    if (setup.state == State::kWorking) put_in_place(setup);
    if (setup.state == State::kDone) {
        say(1.0F, "Ready");
        return 0;
    }
    // the reason goes last: the launcher shows the end of what was printed
    std::printf("%s%s\n", setup.wrong_rom ? "wrong-input game " : "", setup.problem.c_str());
    std::fflush(stdout);
    return 1;
}

int run_setup(const SetupOptions& options) {
    // A click on the window counts even when it was not the one in front (after the file dialog, or a drop).
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    const std::string own = program_folder();
    Setup setup = setup_of(options);
    std::error_code ignored;
    setup.installed = fs::exists(data_of(setup) / "level_00.wsl", ignored);
    setup.outdated = setup.installed && !data_current(utf8(data_of(setup)) + "/");

    SDL_Window* window = SDL_CreateWindow("WildSide - Setup", 960, 768, SDL_WINDOW_RESIZABLE);
    SDL_Renderer* renderer = window != nullptr ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (renderer == nullptr) return 1;
    SDL_SetRenderLogicalPresentation(renderer, kWidth, kHeight, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_Texture* canvas =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight);
    SDL_SetTextureScaleMode(canvas, SDL_SCALEMODE_PIXELART);
    SDL_Texture* logo = nullptr;
    if (SDL_Surface* picture = SDL_LoadPNG((own + "logo.png").c_str())) {
        logo = SDL_CreateTextureFromSurface(renderer, picture);
        SDL_DestroySurface(picture);
        SDL_SetTextureScaleMode(logo, SDL_SCALEMODE_LINEAR);
    }

    Framebuffer fb(kWidth, kHeight);
    std::vector<uint8_t> rgba(static_cast<size_t>(kWidth) * kHeight * 4);
    Chosen answer;
    bool running = true, browsing = false, raise = false;
    float x = -1, y = -1;
    if (!options.rom.empty()) start(setup, options.rom);
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            SDL_ConvertEventToRenderCoordinates(renderer, &event);
            const bool busy = setup.state == State::kWorking;
            const auto launch = [&]() {
                if (!busy && setup.installed && play(setup, window)) running = false;
            };
            if (event.type == SDL_EVENT_QUIT) running = false;
            if (event.type == SDL_EVENT_MOUSE_MOTION) {
                x = event.motion.x;
                y = event.motion.y;
            }
            if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
                start(setup, event.drop.data);
                raise = true;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER))
                launch();
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
                if (inside(event.button.x, event.button.y, kPlayLeft, kPlayTop, kPlayWidth, kPlayHeight)) {
                    launch();
                } else if (!busy && !browsing &&
                           inside(event.button.x, event.button.y, kBoxLeft, kBoxTop, kBoxWidth, kBoxHeight)) {
                    static const SDL_DialogFileFilter filters[] = {
                        {"Mega Drive ROM or archive", "md;bin;gen;zip;rar;7z;tar;gz;tgz;bz2;xz"}, {"All files", "*"}};
                    browsing = true;
                    SDL_ShowOpenFileDialog(chosen, &answer, window, filters, 2, nullptr, false);
                }
            }
        }
        std::string file;
        SDL_LockMutex(answer.lock);
        if (answer.closed) {
            answer.closed = browsing = false;
            file.swap(answer.file);
            raise = true;
        }
        SDL_UnlockMutex(answer.lock);
        if (!file.empty()) start(setup, file);

        const State before = setup.state;
        follow(setup);
        if (before == State::kWorking && setup.state != State::kWorking) raise = true;
        if (raise) {  // so that the next click or Enter is the player's Play, not the window's waking up
            SDL_RaiseWindow(window);
            raise = false;
        }

        const bool working = setup.state == State::kWorking;
        draw(fb, setup, !working && inside(x, y, kBoxLeft, kBoxTop, kBoxWidth, kBoxHeight),
             inside(x, y, kPlayLeft, kPlayTop, kPlayWidth, kPlayHeight));
        for (size_t i = 0; i < fb.pixels().size(); ++i) {
            const Tint c = colour_of(fb.pixels()[i]);
            rgba[i * 4] = c.r;
            rgba[i * 4 + 1] = c.g;
            rgba[i * 4 + 2] = c.b;
            rgba[i * 4 + 3] = 255;
        }
        SDL_UpdateTexture(canvas, nullptr, rgba.data(), kWidth * 4);
        SDL_SetRenderDrawColor(renderer, 10, 14, 40, 255);
        SDL_RenderClear(renderer);
        SDL_RenderTexture(renderer, canvas, nullptr, nullptr);
        if (logo != nullptr) {
            float w = 0, h = 0;
            SDL_GetTextureSize(logo, &w, &h);
            const float tall = 132, wide = tall * w / h;
            const SDL_FRect top{(kWidth - wide) / 2, 10, wide, tall};
            SDL_RenderTexture(renderer, logo, nullptr, &top);
            const float small = 126, low = small * h / w;
            const float lift = working ? static_cast<float>(SDL_GetTicks() / 400 % 2) * 3 : 0;
            const SDL_FRect label{kLabelLeft + (kLabelWidth - small) / 2, kLabelTop + (kLabelHeight - 20 - low) / 2 - lift,
                                  small, low};
            SDL_RenderTexture(renderer, logo, nullptr, &label);
        }
        const bool over = setup.state == State::kDone || setup.state == State::kFailed;
        if (!options.shot.empty() && (options.rom.empty() || over)) {
            if (SDL_Surface* seen = SDL_RenderReadPixels(renderer, nullptr)) {
                SDL_SavePNG(seen, options.shot.c_str());
                SDL_DestroySurface(seen);
            }
            running = false;
        }
        SDL_RenderPresent(renderer);
        SDL_Delay(16);
    }
    if (setup.process != nullptr) {  // closed half way through
        SDL_KillProcess(setup.process, true);
        SDL_WaitProcess(setup.process, true, nullptr);
        SDL_DestroyProcess(setup.process);
        fs::remove_all(fresh_of(setup), ignored);
    }
    SDL_DestroyMutex(answer.lock);
    SDL_DestroyTexture(logo);
    SDL_DestroyTexture(canvas);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return setup.state == State::kFailed ? 1 : 0;
}

}  // namespace ws
