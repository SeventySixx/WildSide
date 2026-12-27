#include "render/menu.hpp"

#include <algorithm>
#include <iterator>
#include <sstream>

#include "render/menu_font.hpp"

namespace ws {

namespace {

// The logo's colours: deep teal panels, cyan edges.
enum : uint8_t { kClear, kShade, kPanel, kPanelLight, kEdge, kEdgeDark, kBright, kText, kDim, kShadow, kMiddle, kFoot };

constexpr MenuInk kPlain{kBright, kText, kEdge, kShadow}, kLit{kBright, kBright, kMiddle, kShadow},
    kFaint{kText, kDim, kEdgeDark, kShadow}, kHead{kBright, kEdge, kEdge, kShadow}, kOnEdge{kPanel, kPanel, kPanel, 0};

// The menu's picture is twice the game's, so that its letters have the detail; these are its pixels.
constexpr int kBoxLeft = 20, kBoxTop = 64, kBoxWidth = 600, kBoxHeight = 376;
constexpr int kTabsTop = 124, kTabHeight = 28;
constexpr int kRowsTop = 170, kRowHeight = 30;
constexpr int kRowLeft = kBoxLeft + 20, kRowWidth = kBoxWidth - 40;
constexpr int kHintTop = kBoxTop + kBoxHeight - 24;

constexpr const char* kTabNames[kMenuTabs] = {"GIOCO", "VIDEO", "AUDIO", "CONTROLLI", "SHADERS", "MODS"};

struct TabBox {
    int left, width;
};

// Each tab is as wide as its name, the room left over shared out.
TabBox tab_box(int tab) {
    int names = 0;
    for (const char* name : kTabNames) names += menu_text_width(name);
    const int room = kRowWidth - names;
    int left = kRowLeft;
    for (int i = 0;; ++i) {
        const int width = menu_text_width(kTabNames[i]) + room / kMenuTabs;
        if (i == tab) return {left, width};
        left += width;
    }
}

const char* yes_no(bool value) { return value ? "SI" : "NO"; }

struct Row {
    const char* label;
    std::string value;  // empty: a command, not a setting
};

Row row_of(int tab, int row, const Settings& s, const Controls& c) {
    switch (tab) {
        case kTabGame: {
            static constexpr const char* kCommands[3] = {"RIPRENDI", "TORNA AL TITOLO", "ESCI DAL GIOCO"};
            return {kCommands[row], ""};
        }
        case kTabVideo:
            switch (row) {
                case 0: return {"SCHERMO INTERO", yes_no(s.fullscreen)};
                case 1: return {"FINESTRA", "X" + std::to_string(s.scale)};
                case 2: return {"SCALATURA", s.integer_scale ? "INTERA" : "ADATTA"};
                case 3: return {"FORMATO", s.wide_pixels ? "4:3" : "PIXEL"};
                case 4: return {"IMMAGINE", s.smooth ? "MORBIDA" : "NETTA"};
                default: return {"VSYNC", yes_no(s.vsync)};
            }
        case kTabAudio:
            if (row == 0) return {"VOLUME", std::to_string(s.volume * 10) + "%"};
            return {"MUTO", yes_no(s.mute)};
        case kTabControls:
            if (row == 0) return {"PULSANTI", "MODO " + std::to_string(c.mode + 1)};
            if (row == 1) return {"CORSA", c.fast ? "SEMPRE" : "A RICHIESTA"};
            return {"DUE CONTROLLER", yes_no(c.two_pads)};
        default: return {"", ""};
    }
}

int turned(int value, int step, int count) { return (value + step + count) % count; }

// Steps the value of the chosen row; a command answers with what it asks for.
MenuAction change(Menu& menu, Settings& s, Controls& c, int step) {
    switch (menu.tab) {
        case kTabGame:
            if (menu.row == 0) return MenuAction::kClose;
            return menu.row == 1 ? MenuAction::kTitle : MenuAction::kQuit;
        case kTabVideo:
            switch (menu.row) {
                case 0: s.fullscreen = !s.fullscreen; break;
                case 1: s.scale = std::clamp(s.scale + step, kMinScale, kMaxScale); break;
                case 2: s.integer_scale = !s.integer_scale; break;
                case 3: s.wide_pixels = !s.wide_pixels; break;
                case 4: s.smooth = !s.smooth; break;
                default: s.vsync = !s.vsync; break;
            }
            break;
        case kTabAudio:
            if (menu.row == 0)
                s.volume = std::clamp(s.volume + step, 0, kMaxVolume);
            else
                s.mute = !s.mute;
            break;
        case kTabControls:
            if (menu.row == 0)
                c.mode = turned(c.mode, step, kControlModes);
            else if (menu.row == 1)
                c.fast = !c.fast;
            else
                c.two_pads = !c.two_pads;
            break;
        default: break;
    }
    return MenuAction::kNone;
}

void show_tab(Menu& menu, int tab) {
    menu.tab = turned(tab, 0, kMenuTabs);
    menu.row = 0;
}

int row_at(int tab, int x, int y) {
    if (x < kRowLeft || x >= kRowLeft + kRowWidth || y < kRowsTop) return -1;
    const int row = (y - kRowsTop) / kRowHeight;
    return row < menu_rows(tab) ? row : -1;
}

// Positions of the menu's picture on the finer one, and a width of that one back.
int fine_x(int x) { return x * kMenuSmallWidth / kMenuWidth; }
int fine_y(int y) { return y * kMenuSmallHeight / kMenuHeight; }
int coarse_width(const char* text) { return menu_text_width(text) * kMenuWidth / kMenuSmallWidth; }

void centred(Framebuffer& small, int y, const char* text, const MenuInk& ink) {
    draw_menu_text(small, (small.width() - menu_text_width(text)) / 2, fine_y(y), text, ink);
}

// A box with its corners cut, edged in two tones.
void panel(Framebuffer& fb, int x, int y, int w, int h, uint8_t fill, uint8_t edge) {
    fb.fill_rect(x + 4, y, w - 8, h, edge);
    fb.fill_rect(x, y + 4, w, h - 8, edge);
    fb.fill_rect(x + 2, y + 2, w - 4, h - 4, edge);
    fb.fill_rect(x + 4, y + 4, w - 8, h - 8, fill);
}

// What the three buttons do in a mode, as apply_controls has it.
std::string button_roles(const Controls& c) {
    static constexpr const char* kRoles[3] = {"CORSA", "SALTO", "POTERE"};
    Controls plain = c;
    plain.fast = false;
    constexpr uint16_t kButtons[3] = {kBtnAction, kBtnJump, kBtnSpecial};
    std::string out;
    for (int button = 0; button < 3; ++button) {
        const uint16_t does = apply_controls(plain, kButtons[button]);
        for (int role = 0; role < 3; ++role)
            if (does == kButtons[role]) out += std::string(button == 0 ? "X:" : button == 1 ? "  A:" : "  B:") + kRoles[role];
    }
    return out;
}

}  // namespace

int menu_rows(int tab) {
    static constexpr int kRows[kMenuTabs] = {3, 6, 2, 3, 0, 0};
    return kRows[tab];
}

void menu_open(Menu& menu) {
    menu.open = true;
    show_tab(menu, kTabGame);
}

MenuAction menu_key(Menu& menu, Settings& settings, Controls& controls, MenuKey key) {
    const int rows = menu_rows(menu.tab);
    switch (key) {
        case MenuKey::kUp:
            if (rows > 0) menu.row = turned(menu.row, -1, rows);
            break;
        case MenuKey::kDown:
            if (rows > 0) menu.row = turned(menu.row, 1, rows);
            break;
        case MenuKey::kLeft:
        case MenuKey::kRight:
            // a command, or a tab with nothing to choose: left and right change tab
            if (menu.tab == kTabGame || rows == 0)
                show_tab(menu, menu.tab + (key == MenuKey::kLeft ? kMenuTabs - 1 : 1));
            else
                change(menu, settings, controls, key == MenuKey::kLeft ? -1 : 1);
            break;
        case MenuKey::kAccept:
            if (rows > 0) return change(menu, settings, controls, 1);
            break;
        case MenuKey::kBack: return MenuAction::kClose;
        case MenuKey::kPreviousTab: show_tab(menu, menu.tab + kMenuTabs - 1); break;
        case MenuKey::kNextTab: show_tab(menu, menu.tab + 1); break;
    }
    return MenuAction::kNone;
}

void menu_point(Menu& menu, int x, int y) {
    const int row = row_at(menu.tab, x, y);
    if (row >= 0) menu.row = row;
}

MenuAction menu_click(Menu& menu, Settings& settings, Controls& controls, int x, int y, bool backwards) {
    if (y >= kTabsTop && y < kTabsTop + kTabHeight) {
        for (int tab = 0; tab < kMenuTabs; ++tab)
            if (x >= tab_box(tab).left && x < tab_box(tab).left + tab_box(tab).width) show_tab(menu, tab);
        return MenuAction::kNone;
    }
    const int row = row_at(menu.tab, x, y);
    if (row < 0) return MenuAction::kNone;
    menu.row = row;
    // the value stands at the right end: its "<" is left of its middle
    const int value_width = coarse_width(row_of(menu.tab, row, settings, controls).value.c_str());
    const bool left = backwards || (value_width > 0 && x >= kRowLeft + kRowWidth / 2 &&
                                    x < kRowLeft + kRowWidth - 24 - value_width / 2);
    return change(menu, settings, controls, left ? -1 : 1);
}

void render_menu(Framebuffer& fb, Framebuffer& small, const Menu& menu, const Settings& settings,
                 const Controls& controls) {
    fb.clear(kShade);
    small.clear(kClear);
    panel(fb, kBoxLeft, kBoxTop, kBoxWidth, kBoxHeight, kPanel, kEdge);
    for (int tab = 0; tab < kMenuTabs; ++tab) {
        const TabBox box = tab_box(tab);
        const bool shown = tab == menu.tab;
        panel(fb, box.left, kTabsTop, box.width, kTabHeight, shown ? kEdge : kPanelLight, shown ? kBright : kEdgeDark);
        draw_menu_text(fb, box.left + (box.width - menu_text_width(kTabNames[tab])) / 2, kTabsTop + 7, kTabNames[tab],
                       shown ? kOnEdge : kPlain);
    }
    fb.fill_rect(kRowLeft, kTabsTop + kTabHeight + 6, kRowWidth, 2, kEdgeDark);
    for (int row = 0; row < menu_rows(menu.tab); ++row) {
        const int y = kRowsTop + row * kRowHeight;
        const bool chosen = row == menu.row;
        if (chosen) panel(fb, kRowLeft, y, kRowWidth, kRowHeight - 4, kPanelLight, kEdge);
        const Row line = row_of(menu.tab, row, settings, controls);
        const MenuInk& ink = chosen ? kLit : kPlain;
        if (line.value.empty()) {
            centred(small, y + 8, line.label, ink);
            continue;
        }
        draw_menu_text(small, fine_x(kRowLeft + 14), fine_y(y + 8), line.label, ink);
        const std::string value = chosen ? "< " + line.value + " >" : line.value;
        const int right = kRowLeft + kRowWidth - 14 - (chosen ? 0 : 24);
        draw_menu_text(small, fine_x(right) - menu_text_width(value.c_str()), fine_y(y + 8), value.c_str(), ink);
    }
    const int below = kRowsTop + menu_rows(menu.tab) * kRowHeight + 16;
    if (menu.tab == kTabControls) {
        centred(small, below, "CONTROLLER", kHead);
        centred(small, below + 18, button_roles(controls).c_str(), kPlain);
        centred(small, below + 36, "START: PAUSA   L3+R3: QUESTO MENU", kPlain);
        centred(small, below + 62, "TASTIERA", kHead);
        centred(small, below + 80, "FRECCE  Z/SPAZIO  X  C  INVIO  F1", kPlain);
    } else if (menu.tab == kTabMods) {
        centred(small, kRowsTop + 70, "NESSUNA MOD INSTALLATA", kLit);
        centred(small, kRowsTop + 96, "IL SUPPORTO ALLE MOD NON E ANCORA PRESENTE", kFaint);
    }
    centred(small, kHintTop + 4, "Q/E LB/RB: SCHEDA  INVIO/A: OK  ESC/B: CHIUDI", kFaint);
}

MenuColour menu_colour(uint8_t index) {
    static constexpr MenuColour kColours[] = {
        {0, 0, 0, 0},         {0, 8, 12, 170},      {4, 30, 38, 245},    {10, 62, 74, 255},  {24, 214, 220, 255},
        {14, 112, 122, 255},  {235, 255, 255, 255}, {150, 224, 228, 255}, {92, 150, 158, 255},
        {0, 10, 16, 255},     {120, 244, 248, 255}, {60, 190, 205, 255}};
    return kColours[index < std::size(kColours) ? index : 0];
}

std::string write_settings(const Settings& s, const Controls& c) {
    std::ostringstream out;
    out << "fullscreen " << s.fullscreen << "\nscale " << s.scale << "\ninteger_scale " << s.integer_scale
        << "\nwide_pixels " << s.wide_pixels << "\nsmooth " << s.smooth << "\nvsync " << s.vsync << "\nvolume " << s.volume
        << "\nmute " << s.mute << "\nbuttons " << c.mode << "\nalways_run " << c.fast
        << "\ntwo_pads " << c.two_pads << "\n";
    return out.str();
}

void read_settings(const std::string& text, Settings& s, Controls& c) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string name;
        int v = 0;
        if (!(words >> name >> v)) continue;
        if (name == "fullscreen") s.fullscreen = v != 0;
        else if (name == "scale") s.scale = std::clamp(v, kMinScale, kMaxScale);
        else if (name == "integer_scale") s.integer_scale = v != 0;
        else if (name == "wide_pixels") s.wide_pixels = v != 0;
        else if (name == "smooth") s.smooth = v != 0;
        else if (name == "vsync") s.vsync = v != 0;
        else if (name == "volume") s.volume = std::clamp(v, 0, kMaxVolume);
        else if (name == "mute") s.mute = v != 0;
        else if (name == "buttons") c.mode = std::clamp(v, 0, kControlModes - 1);
        else if (name == "always_run") c.fast = v != 0;
        else if (name == "two_pads") c.two_pads = v != 0;
    }
}

}  // namespace ws
