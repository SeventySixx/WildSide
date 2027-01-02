#include "render/menu.hpp"

#include <cstddef>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iterator>
#include <sstream>

#include "render/menu_font.hpp"

namespace ws {

namespace {

// The logo's colours: deep teal panels, cyan edges. The "glass" ones let the game be seen.
enum : uint8_t {
    kClear, kShade, kPanel, kPanelLight, kEdge, kEdgeDark, kBright, kText, kDim, kShadow, kMiddle, kFoot, kGlass, kGlassLight
};

constexpr MenuInk kPlain{kBright, kText, kEdge, kShadow}, kLit{kBright, kBright, kMiddle, kShadow},
    kFaint{kText, kDim, kEdgeDark, kShadow}, kHead{kBright, kEdge, kEdge, kShadow}, kOnEdge{kPanel, kPanel, kPanel, 0};

// The menu's picture is twice the game's, so that its letters have the detail; these are its pixels.
constexpr int kBoxLeft = 20, kBoxTop = 64, kBoxWidth = 600, kBoxHeight = 376;
constexpr int kTabsTop = 124, kTabHeight = 28;
constexpr int kRowsTop = 168, kRowHeight = 29;
constexpr int kRowLeft = kBoxLeft + 20, kRowWidth = kBoxWidth - 40;
constexpr int kGameRowWidth = kPreviewLeft - 16 - kRowLeft;  // the game tab leaves room for the slot's picture
constexpr int kHintTop = kBoxTop + kBoxHeight - 24;
constexpr int kVisibleRows = 7;  // room is left below for a line or two
// The game tab has two more, closer together, so that all of them show over its two lines.
constexpr int row_height(int tab) { return tab == kTabHacks ? 21 : tab == kTabGame || tab == kTabVideo || tab == kTabHacks ? 23 : kRowHeight; }
constexpr int visible_rows(int tab) { return tab == kTabGame ? 9 : tab == kTabHacks ? 11 : tab == kTabVideo ? 10 : kVisibleRows; }

// The rows of the hacks tab, and what the jump one can be.
enum HackRow { kHackFlash, kHackItems, kHackMask, kHackSolid, kHackMirror, kHackJump, kHackInvincible, kHackLives, kHackTime, kHackDiamonds, kHackSpeed, kHackRows };
constexpr const char* kJumpNames[] = {"OFF", "DOUBLE JUMP", "MOON JUMP"};

constexpr const char* kTabNames[kMenuTabs] = {"GAME", "VIDEO", "AUDIO", "CONTROLS", "SHADERS", "HACKS"};

// In the settings file.
constexpr const char* kBindNames[kBinds] = {"up",    "down",  "left",   "right", "run",  "jump", "jump2",
                                            "power", "start", "rewind", "save",  "load", "menu"};

enum GameRow { kGameResume, kGameSave, kGameLoad, kGameSlot, kGameAutosave, kGameCoop, kGameTitle, kGameQuit, kGameRows };
enum ControlRow { kRowRun, kRowTwoPads, kRowDeadZone, kRowVibration, kRowBinds };
constexpr int kRowDefaults = kRowBinds + static_cast<int>(kBinds), kControlsRows = kRowDefaults + 1;
// Along a filter's row in the list.
enum FilterColumn { kColumnCheck, kColumnDown, kColumnUp, kColumnOptions };
constexpr int kCheckLeft = kRowLeft + 20, kNameLeft = kRowLeft + 48, kDownCentre = 432, kUpCentre = 468, kOptionsCentre = 545;
// The smoothers lead the chain and only one is on: they share a number and are joined by a bracket.
constexpr int kSmoothers = 2;
constexpr int kKeyColumn = 330, kPadColumn = 500, kColumnSplit = 415;  // of a binding's row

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

const char* yes_no(bool value) { return value ? "YES" : "NO"; }
const char* on_off(bool value) { return value ? "ON" : "OFF"; }

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::string slot_name(int slot) { return slot == kAutoSlot ? "AUTO" : std::to_string(slot + 1); }

const retrofx::Effect& effect_at(const Settings& s, int place) {
    return retrofx::effects()[static_cast<size_t>(s.shaders.items()[static_cast<size_t>(place)].effect)];
}

int parameters_of(const Settings& s, int place) { return static_cast<int>(effect_at(s, place).parameters.size()); }

int filter_count() { return static_cast<int>(retrofx::effects().size()); }

// A filter's page: on or off, its place, its parameters, back to the defaults, back to the list.
enum PageRow { kPageEnabled, kPagePlace, kPageParameters };

int rows_of(const Menu& menu, const Settings& s) {
    switch (menu.tab) {
        case kTabGame: return kGameRows;
        case kTabVideo: return 10;
        case kTabAudio: return 3;
        case kTabControls: return kControlsRows;
        case kTabHacks: return kHackRows;  // changes to how the original plays and looks
        case kTabShaders: return menu.filter < 0 ? 1 + filter_count() : kPageParameters + parameters_of(s, menu.filter) + 2;
        default: return 0;
    }
}

bool is_binding(const Menu& menu, int row) { return menu.tab == kTabControls && row >= kRowBinds && row < kRowDefaults; }

std::string binding_label(int action) {
    switch (action) {
        case kBindRun: return "RUN";
        case kBindJump: return "JUMP";
        case kBindJump2: return "JUMP (2ND)";
        case kBindPower: return "POWER";
        case kBindUp: return "UP";
        case kBindDown: return "DOWN";
        case kBindLeft: return "LEFT";
        case kBindRight: return "RIGHT";
        case kBindStart: return "PAUSE / START";
        case kBindRewind: return "REWIND";
        case kBindSave: return "QUICK SAVE";
        case kBindLoad: return "QUICK LOAD";
        default: return "MENU (EXTRA)";
    }
}

// The name of what is bound in one of the two columns of an action's row.
std::string bound_text(const Menu& menu, int action, bool pad, const MenuView& view) {
    if (menu.binding == action + (pad ? kBinds : 0)) return "PRESS...";
    const std::string name = upper(pad ? view.pads[static_cast<size_t>(action)] : view.keys[static_cast<size_t>(action)]);
    return name.empty() ? "-" : name;
}

struct Row {
    std::string label;
    std::string value;  // empty: a command, not a setting
};

std::string number_text(const retrofx::Parameter& p, float value) {
    if (!p.names.empty()) {
        const int i = std::clamp(static_cast<int>(value - p.lowest + 0.5F), 0, static_cast<int>(p.names.size()) - 1);
        return upper(p.names[static_cast<size_t>(i)]);
    }
    char text[32];
    std::snprintf(text, sizeof text, "%g", static_cast<double>(value));
    return text;
}

std::string signed_text(int value) { return (value > 0 ? "+" : "") + std::to_string(value); }

Row row_of(const Menu& menu, int row, const Settings& s, const Controls& c) {
    switch (menu.tab) {
        case kTabGame:
            switch (row) {
                case kGameResume: return {"RESUME", ""};
                case kGameSave: return {"SAVE GAME", ""};
                case kGameLoad: return {"LOAD GAME", ""};
                case kGameSlot: return {"SLOT", slot_name(s.slot)};
                case kGameAutosave: return {"AUTOSAVE", on_off(s.autosave)};
                case kGameCoop: return {"CO-OP DIFFICULTY", s.coop_hard ? "HARD" : "NORMAL"};
                case kGameTitle: return {"BACK TO TITLE", ""};
                default: return {"QUIT GAME", ""};
            }
        case kTabVideo:
            switch (row) {
                case 0: return {"FULL SCREEN", yes_no(s.fullscreen)};
                case 1: return {"WIDESCREEN", on_off(s.widescreen)};
                case 2: return {"WINDOW SIZE", "X" + std::to_string(s.scale)};
                case 3: return {"SCALING", s.integer_scale ? "INTEGER" : "FIT"};
                case 4: return {"ASPECT", s.wide_pixels ? "4:3" : "SQUARE PIXELS"};
                case 5: return {"PICTURE", s.smooth ? "SMOOTH" : "SHARP"};
                case 6: return {"BRIGHTNESS", signed_text(s.brightness)};
                case 7: return {"CONTRAST", signed_text(s.contrast)};
                case 8: return {"SATURATION", signed_text(s.saturation)};
                default: return {"VSYNC", yes_no(s.vsync)};
            }
        case kTabAudio:
            if (row == 0) return {"MUSIC", std::to_string(s.music * 10) + "%"};
            if (row == 1) return {"SOUND EFFECTS", std::to_string(s.effects * 10) + "%"};
            return {"MUTE", yes_no(s.mute)};
        case kTabControls: {
            if (row == kRowRun) return {"RUN", c.fast ? "ALWAYS" : "HOLD BUTTON"};
            if (row == kRowTwoPads) return {"TWO CONTROLLERS", yes_no(c.two_pads)};
            if (row == kRowDeadZone) return {"STICK DEAD ZONE", std::to_string(s.dead_zone) + "%"};
            if (row == kRowVibration) return {"VIBRATION", on_off(s.vibration)};
            if (row == kRowDefaults) return {"DEFAULT KEYS AND BUTTONS", ""};
            return {binding_label(row - kRowBinds), ""};  // its two columns are drawn by render_menu
        }
        case kTabHacks:
            switch (row) {
                case kHackFlash: return {"ENEMIES FLASH WHEN HIT", on_off(s.flash_hits)};
                case kHackLives: return {"INFINITE LIVES", on_off(s.infinite_lives)};
                case kHackItems: return {"ITEMS NEVER VANISH", on_off(s.keep_items)};
                case kHackJump: return {"JUMP HACK", kJumpNames[s.jump_hack]};
                case kHackTime: return {"INFINITE TIME", on_off(s.infinite_time)};
                case kHackDiamonds: return {"INFINITE DIAMONDS", on_off(s.infinite_diamonds)};
                case kHackMask: return {"SAME MASK INCREMENTS LIFE", on_off(s.mask_life)};
                case kHackInvincible: return {"INVINCIBILITY", on_off(s.invincible)};
                case kHackSpeed: return {"GAME SPEED", std::to_string(s.game_speed) + "%"};
                case kHackSolid: return {"SOLID PLAYERS (CO-OP)", on_off(s.solid_players)};
                default: return {"MIRROR MODE", on_off(s.mirror)};
            }
        case kTabShaders: {
            if (menu.filter < 0) {
                if (row == 0) return {"SEE THROUGH THE MENU", yes_no(s.see_through)};
                return {std::to_string(std::max(1, row - 1)) + ". " + upper(effect_at(s, row - 1).name), ""};  // drawn by render_menu
            }
            const retrofx::Item& item = s.shaders.items()[static_cast<size_t>(menu.filter)];
            const int parameters = parameters_of(s, menu.filter);
            if (row == kPageEnabled) return {"ENABLED", on_off(item.enabled)};
            if (row == kPagePlace)
                return {"DRAWN IN PLACE",
                        std::to_string(std::max(1, menu.filter)) + " OF " + std::to_string(filter_count() - 1) +
                            (s.shaders.movable(menu.filter, -1) || s.shaders.movable(menu.filter, 1) ? "" : " (ALWAYS)")};
            if (row < kPageParameters + parameters) {
                const size_t i = static_cast<size_t>(row - kPageParameters);
                const retrofx::Parameter& p = effect_at(s, menu.filter).parameters[i];
                return {upper(p.name), number_text(p, item.values[i])};
            }
            return {row == kPageParameters + parameters ? "DEFAULT VALUES" : "BACK", ""};
        }
        default: return {"", ""};
    }
}

int turned(int value, int step, int count) { return (value + step + count) % count; }

bool is_filter(const Menu& menu, int row) { return menu.tab == kTabShaders && menu.filter < 0 && row > 0; }

// What a filter's row has: an arrow is there only if the filter can go that way, "options" only if it has any.
bool has_column(const Settings& s, int row, int column) {
    if (column == kColumnDown) return s.shaders.movable(row - 1, 1);
    if (column == kColumnUp) return s.shaders.movable(row - 1, -1);
    return column != kColumnOptions || parameters_of(s, row - 1) > 0;
}

// Where along a filter's row the cursor is: on the check box if the row lacks what the column asks for.
int filter_column(const Menu& menu, const Settings& s, int row) {
    return has_column(s, row, menu.column) ? menu.column : static_cast<int>(kColumnCheck);
}

// The column a point of a filter's row is over; the name counts as the check box.
int column_at(const Settings& s, int row, int x) {
    int column = kColumnCheck;
    if (x >= kOptionsCentre - 50)
        column = kColumnOptions;
    else if (x >= (kDownCentre + kUpCentre) / 2)
        column = kColumnUp;
    else if (x >= kDownCentre - 20)
        column = kColumnDown;
    return has_column(s, row, column) ? column : static_cast<int>(kColumnCheck);
}

// Keeps the chosen row among those shown.
void scroll(Menu& menu, const Settings& s) {
    const int shown = visible_rows(menu.tab), rows = rows_of(menu, s);
    if (menu.row < 0) {
        menu.top = 0;
        return;
    }
    menu.top = std::clamp(menu.top, std::max(0, menu.row - shown + 1), menu.row);
    menu.top = std::clamp(menu.top, 0, std::max(0, rows - shown));
}

void leave_page(Menu& menu, const Settings& s) {
    menu.row = menu.filter + 1;
    menu.filter = -1;
    menu.top = 0;
    scroll(menu, s);
}

// Moves the filter at `place` earlier or later; the place it is at afterwards.
int move_filter(Settings& s, int place, int by) { return s.shaders.move(place, by) ? place + by : place; }

// Steps the value of the chosen row (`accept`: chosen rather than stepped); a command answers with what it asks for.
MenuAction change(Menu& menu, Settings& s, Controls& c, int step, bool accept) {
    switch (menu.tab) {
        case kTabGame:
            switch (menu.row) {
                case kGameResume: return MenuAction::kClose;
                case kGameSave: return MenuAction::kSave;
                case kGameLoad: return MenuAction::kLoad;
                case kGameSlot: s.slot = turned(s.slot, step, kSlots); break;
                case kGameAutosave: s.autosave = !s.autosave; break;
                case kGameCoop: s.coop_hard = !s.coop_hard; break;
                case kGameTitle: return MenuAction::kTitle;
                default: return MenuAction::kQuit;
            }
            break;
        case kTabVideo:
            switch (menu.row) {
                case 0: s.fullscreen = !s.fullscreen; break;
                case 1: s.widescreen = !s.widescreen; break;
                case 2: s.scale = std::clamp(s.scale + step, kMinScale, kMaxScale); break;
                case 3: s.integer_scale = !s.integer_scale; break;
                case 4: s.wide_pixels = !s.wide_pixels; break;
                case 5: s.smooth = !s.smooth; break;
                case 6: s.brightness = std::clamp(s.brightness + step, -kMaxTone, kMaxTone); break;
                case 7: s.contrast = std::clamp(s.contrast + step, -kMaxTone, kMaxTone); break;
                case 8: s.saturation = std::clamp(s.saturation + step, -kMaxTone, kMaxTone); break;
                default: s.vsync = !s.vsync; break;
            }
            break;
        case kTabAudio:
            if (menu.row == 0)
                s.music = std::clamp(s.music + step, 0, kMaxVolume);
            else if (menu.row == 1)
                s.effects = std::clamp(s.effects + step, 0, kMaxVolume);
            else
                s.mute = !s.mute;
            break;
        case kTabHacks:
            switch (menu.row) {
                case kHackFlash: s.flash_hits = !s.flash_hits; break;
                case kHackLives: s.infinite_lives = !s.infinite_lives; break;
                case kHackItems: s.keep_items = !s.keep_items; break;
                case kHackJump: s.jump_hack = turned(s.jump_hack, step, static_cast<int>(std::size(kJumpNames))); break;
                case kHackTime: s.infinite_time = !s.infinite_time; break;
                case kHackDiamonds: s.infinite_diamonds = !s.infinite_diamonds; break;
                case kHackMask: s.mask_life = !s.mask_life; break;
                case kHackInvincible: s.invincible = !s.invincible; break;
                case kHackSpeed: s.game_speed = 50 + 25 * turned((s.game_speed - 50) / 25, step, 7); break;  // 50 to 200 by 25
                case kHackSolid: s.solid_players = !s.solid_players; break;
                default: s.mirror = !s.mirror; break;
            }
            break;
        case kTabControls:
            if (menu.row == kRowRun)
                c.fast = !c.fast;
            else if (menu.row == kRowTwoPads)
                c.two_pads = !c.two_pads;
            else if (menu.row == kRowDeadZone)
                s.dead_zone = std::clamp(s.dead_zone + step * kDeadZoneStep, kMinDeadZone, kMaxDeadZone);
            else if (menu.row == kRowVibration)
                s.vibration = !s.vibration;
            else if (menu.row == kRowDefaults) {
                if (accept) {
                    const Settings fresh;
                    s.keys = fresh.keys;
                    s.pads = fresh.pads;
                }
            } else if (accept)
                menu.binding = menu.row - kRowBinds + (menu.column != 0 ? kBinds : 0);
            else
                menu.column = 1 - menu.column;
            break;
        case kTabShaders: {
            if (menu.filter < 0) {
                if (menu.row == 0) {
                    s.see_through = !s.see_through;
                } else if (!accept) {  // along the row
                    for (int to = filter_column(menu, s, menu.row) + step; to >= kColumnCheck && to <= kColumnOptions; to += step)
                        if (has_column(s, menu.row, to)) {
                            menu.column = to;
                            break;
                        }
                } else {
                    switch (filter_column(menu, s, menu.row)) {
                        case kColumnCheck: s.shaders.toggle(menu.row - 1); break;
                        case kColumnDown: menu.row = 1 + move_filter(s, menu.row - 1, 1); break;
                        case kColumnUp: menu.row = 1 + move_filter(s, menu.row - 1, -1); break;
                        default:
                            menu.filter = menu.row - 1;
                            menu.row = menu.top = 0;
                            break;
                    }
                }
                break;
            }
            const int parameters = parameters_of(s, menu.filter);
            if (menu.row == kPageEnabled)
                s.shaders.toggle(menu.filter);
            else if (menu.row == kPagePlace)
                menu.filter = move_filter(s, menu.filter, step);
            else if (menu.row < kPageParameters + parameters)
                static_cast<void>(s.shaders.adjust(menu.filter, menu.row - kPageParameters, step));
            else if (accept && menu.row == kPageParameters + parameters)
                s.shaders.reset(menu.filter);
            else if (accept)
                leave_page(menu, s);
            break;
        }
        default: break;
    }
    return MenuAction::kNone;
}

// Shows a tab with the cursor on the tabs.
void show_tab(Menu& menu, int tab) {
    menu.tab = turned(tab, 0, kMenuTabs);
    menu.filter = menu.binding = -1;
    menu.top = 0;
    menu.row = kRowTabs;
}

// On the game tab only the slot and the autosave have values; its commands answer to accept alone.
bool is_command(const Menu& menu) {
    if (menu.tab == kTabControls) return menu.row == kRowDefaults;
    return menu.tab == kTabGame && menu.row != kGameSlot && menu.row != kGameAutosave && menu.row != kGameCoop;
}

int row_width(int tab) { return tab == kTabGame ? kGameRowWidth : kRowWidth; }

// The row under a point, with no regard to whether the tab has that many.
int row_at(const Menu& menu, int x, int y) {
    if (x < kRowLeft || x >= kRowLeft + row_width(menu.tab) || y < kRowsTop) return -1;
    const int place = (y - kRowsTop) / row_height(menu.tab);
    return place < visible_rows(menu.tab) ? menu.top + place : -1;
}

// Positions of the menu's picture on the finer one, and a width of that one back.
int fine_x(int x) { return x * kMenuSmallWidth / kMenuWidth; }
int fine_y(int y) { return y * kMenuSmallHeight / kMenuHeight; }
int coarse_width(const char* text) { return menu_text_width(text) * kMenuWidth / kMenuSmallWidth; }

void centred_at(Framebuffer& small, int centre, int y, const char* text, const MenuInk& ink) {
    draw_menu_text(small, fine_x(centre) - menu_text_width(text) / 2, fine_y(y), text, ink);
}

void centred(Framebuffer& small, int y, const char* text, const MenuInk& ink) {
    centred_at(small, kMenuWidth / 2, y, text, ink);
}

// A box with its corners cut, edged in two tones.
void panel(Framebuffer& fb, int x, int y, int w, int h, uint8_t fill, uint8_t edge) {
    fb.fill_rect(x + 4, y, w - 8, h, edge);
    fb.fill_rect(x, y + 4, w, h - 8, edge);
    fb.fill_rect(x + 2, y + 2, w - 4, h - 4, edge);
    fb.fill_rect(x + 4, y + 4, w - 8, h - 8, fill);
}

// A small arrow head pointing up or down, centred on x, its top at y.
void arrow(Framebuffer& fb, int x, int y, bool down, uint8_t colour) {
    for (int i = 0; i < 4; ++i) fb.fill_rect(x - 1 - i * 2, y + (down ? 3 - i : i) * 2, i * 4 + 2, 2, colour);
}

const char* hint_of(const Menu& menu) {
    if (menu.row == kRowTabs) return "LEFT/RIGHT: TAB  ENTER/A: OK  ESC/B: CLOSE";
    if (menu.binding >= 0) return "PRESS IT NOW   ESC OR WAIT: CANCEL   DEL: NONE";
    if (menu.tab == kTabControls && is_binding(menu, menu.row)) return "LEFT/RIGHT: KEY OR PAD   ENTER/A: CHANGE";
    if (menu.tab == kTabShaders && menu.filter < 0) return "LEFT/RIGHT: ALONG THE LINE  ENTER/A: OK  ESC/B: CLOSE";
    if (menu.tab == kTabShaders) return "LEFT/RIGHT: CHANGE  ESC/B: BACK TO THE LIST";
    return "Q/E LB/RB: TAB  ENTER/A: OK  ESC/B: CLOSE";
}

}  // namespace

int menu_rows(const Menu& menu) { return rows_of(menu, Settings{}); }

void menu_open(Menu& menu) {
    menu.open = true;
    show_tab(menu, kTabGame);
}

void menu_show_slot(Menu& menu) {
    show_tab(menu, kTabGame);
    menu.row = kGameSlot;
}

MenuAction menu_key(Menu& menu, Settings& settings, Controls& controls, MenuKey key) {
    if (menu.binding >= 0) {
        if (key == MenuKey::kBack) menu.binding = -1;
        return MenuAction::kNone;
    }
    const int rows = rows_of(menu, settings);
    MenuAction action = MenuAction::kNone;
    switch (key) {
        case MenuKey::kUp:  // the tabs are one more row, above the first
            menu.row = turned(menu.row - kRowTabs, -1, rows + 1) + kRowTabs;
            break;
        case MenuKey::kDown:
            menu.row = turned(menu.row - kRowTabs, 1, rows + 1) + kRowTabs;
            break;
        case MenuKey::kLeft:
        case MenuKey::kRight:
            if (menu.row == kRowTabs)
                show_tab(menu, menu.tab + (key == MenuKey::kLeft ? kMenuTabs - 1 : 1));
            else if (!is_command(menu))
                action = change(menu, settings, controls, key == MenuKey::kLeft ? -1 : 1, false);
            break;
        case MenuKey::kAccept:
            if (menu.row == kRowTabs) {
                if (rows > 0) menu.row = 0;  // into the tab
            } else {
                action = change(menu, settings, controls, 1, true);
            }
            break;
        case MenuKey::kBack:
            if (menu.filter < 0) return MenuAction::kClose;
            leave_page(menu, settings);
            break;
        case MenuKey::kPreviousTab: show_tab(menu, menu.tab + kMenuTabs - 1); break;
        case MenuKey::kNextTab: show_tab(menu, menu.tab + 1); break;
        case MenuKey::kMoveUp:
        case MenuKey::kMoveDown: {
            if (menu.tab != kTabShaders) break;
            const int by = key == MenuKey::kMoveUp ? -1 : 1;
            if (menu.filter >= 0)
                menu.filter = move_filter(settings, menu.filter, by);
            else if (menu.row > 0)
                menu.row = 1 + move_filter(settings, menu.row - 1, by);
            break;
        }
    }
    scroll(menu, settings);
    return action;
}

void menu_bind(Menu& menu, Settings& settings, int code) {
    if (menu.binding < 0) return;
    std::array<int, kBinds>& of = menu.binding < kBinds ? settings.keys : settings.pads;
    for (int& other : of)
        if (other == code) other = kUnbound;
    of[static_cast<size_t>(menu.binding % kBinds)] = code;
    menu.binding = -1;
}

void menu_point(Menu& menu, const Settings& settings, int x, int y) {
    const int row = row_at(menu, x, y);
    if (menu.binding >= 0 || row < 0 || row >= rows_of(menu, settings)) return;
    menu.row = row;
    if (is_binding(menu, row)) menu.column = x >= kColumnSplit ? 1 : 0;
    if (is_filter(menu, row)) menu.column = column_at(settings, row, x);
}

MenuAction menu_click(Menu& menu, Settings& settings, Controls& controls, int x, int y, bool backwards) {
    if (menu.binding >= 0) {
        menu.binding = -1;
        return MenuAction::kNone;
    }
    if (y >= kTabsTop && y < kTabsTop + kTabHeight) {
        for (int tab = 0; tab < kMenuTabs; ++tab)
            if (x >= tab_box(tab).left && x < tab_box(tab).left + tab_box(tab).width) show_tab(menu, tab);
        return MenuAction::kNone;
    }
    const int row = row_at(menu, x, y);
    if (row < 0 || row >= rows_of(menu, settings)) {
        // the arrows above and below a list that does not fit
        if (x >= kRowLeft && x < kRowLeft + row_width(menu.tab) && menu.tab != kTabGame) {
            if (y >= kRowsTop + kVisibleRows * kRowHeight && y < kHintTop && row >= 0)
                return menu_key(menu, settings, controls, MenuKey::kDown);
            if (y >= kTabsTop + kTabHeight && y < kRowsTop && menu.row > 0)
                return menu_key(menu, settings, controls, MenuKey::kUp);
        }
        return MenuAction::kNone;
    }
    menu.row = row;
    if (is_binding(menu, row)) {
        menu.column = x >= kColumnSplit ? 1 : 0;
        return change(menu, settings, controls, 1, true);
    }
    if (is_filter(menu, row)) {
        menu.column = column_at(settings, row, x);
        const MenuAction action = change(menu, settings, controls, 1, true);
        scroll(menu, settings);
        return action;
    }
    // the value stands at the right end: its "<" is left of its middle
    const int width = row_width(menu.tab);
    const Row line = row_of(menu, row, settings, controls);
    const int value_width = coarse_width(line.value.c_str());
    const bool left = backwards || (value_width > 0 && x >= kRowLeft + width / 2 && x < kRowLeft + width - 24 - value_width / 2);
    const MenuAction action = change(menu, settings, controls, left ? -1 : 1, true);
    scroll(menu, settings);
    return action;
}

void render_menu(Framebuffer& fb, Framebuffer& small, const Menu& menu, const Settings& settings, const Controls& controls,
                 const MenuView& view) {
    // the game shows through on the shaders tab if asked, and while the picture's tone is being set
    const bool glass = (settings.see_through && menu.tab == kTabShaders) ||
                       (menu.tab == kTabVideo && (menu.row == 5 || menu.row == 6));
    const uint8_t body = glass ? kGlass : kPanel, lit_body = glass ? kGlassLight : kPanelLight;
    fb.clear(glass ? kClear : kShade);
    small.clear(kClear);
    panel(fb, kBoxLeft, kBoxTop, kBoxWidth, kBoxHeight, body, kEdge);
    for (int tab = 0; tab < kMenuTabs; ++tab) {
        const TabBox box = tab_box(tab);
        const bool shown = tab == menu.tab;
        // with the cursor on the tabs, the one shown gets a frame around it
        if (shown && menu.row == kRowTabs)
            panel(fb, box.left - 3, kTabsTop - 3, box.width + 6, kTabHeight + 6, kBright, kBright);
        panel(fb, box.left, kTabsTop, box.width, kTabHeight, shown ? kEdge : lit_body, shown ? kBright : kEdgeDark);
        draw_menu_text(fb, box.left + (box.width - menu_text_width(kTabNames[tab])) / 2, kTabsTop + 7, kTabNames[tab],
                       shown ? kOnEdge : kPlain);
    }
    fb.fill_rect(kRowLeft, kTabsTop + kTabHeight + 6, kRowWidth, 2, kEdgeDark);

    const int rows = rows_of(menu, settings), shown = std::min(rows - menu.top, visible_rows(menu.tab));
    const int width = row_width(menu.tab);
    for (int place = 0; place < shown; ++place) {
        const int row = menu.top + place;
        const int tall = row_height(menu.tab), y = kRowsTop + place * tall;
        const bool chosen = row == menu.row;
        if (chosen) panel(fb, kRowLeft, y, width, tall - 3, lit_body, kEdge);
        const Row line = row_of(menu, row, settings, controls);
        const MenuInk& ink = chosen ? kLit : kPlain;
        if (is_filter(menu, row)) {
            const int place_in_chain = row - 1, column = chosen ? filter_column(menu, settings, row) : -1;
            const int middle = y + (tall - 3) / 2;
            // a small frame shows where along the row the cursor is
            const auto focus = [&](int left, int wide) { panel(fb, left, y + 2, wide, tall - 7, kEdgeDark, kBright); };
            if (column == kColumnCheck) focus(kCheckLeft - 5, 24);
            if (column == kColumnDown) focus(kDownCentre - 15, 30);
            if (column == kColumnUp) focus(kUpCentre - 15, 30);
            if (column == kColumnOptions) focus(kOptionsCentre - 46, 92);
            fb.fill_rect(kCheckLeft, middle - 7, 14, 14, kBright);
            fb.fill_rect(kCheckLeft + 2, middle - 5, 10, 10, kShadow);
            if (settings.shaders.items()[static_cast<size_t>(place_in_chain)].enabled)
                fb.fill_rect(kCheckLeft + 4, middle - 3, 6, 6, kMiddle);
            if (place_in_chain < kSmoothers) {  // the bracket, a piece on each of the rows it joins
                const int x = kRowLeft + 9;
                const int from = place_in_chain == 0 ? middle - 1 : y;
                const int to = place_in_chain == kSmoothers - 1 ? middle + 1 : y + tall;
                fb.fill_rect(x, from, 2, to - from, kBright);
                fb.fill_rect(x, middle - 1, kCheckLeft - 2 - x, 2, kBright);
            }
            draw_menu_text(small, fine_x(kNameLeft), fine_y(y + 8), line.label.c_str(), ink);
            if (has_column(settings, row, kColumnDown)) arrow(fb, kDownCentre, middle - 4, true, kEdge);
            if (has_column(settings, row, kColumnUp)) arrow(fb, kUpCentre, middle - 4, false, kEdge);
            if (parameters_of(settings, place_in_chain) > 0)
                centred_at(small, kOptionsCentre, y + 8, "OPTIONS", column == kColumnOptions ? kHead : ink);
            continue;
        }
        if (is_binding(menu, row)) {
            draw_menu_text(small, fine_x(kRowLeft + 14), fine_y(y + 8), line.label.c_str(), ink);
            for (int column = 0; column < 2; ++column) {
                std::string text = bound_text(menu, row - kRowBinds, column != 0, view);
                const bool picked = chosen && column == menu.column;
                if (picked) text = "< " + text + " >";
                centred_at(small, column == 0 ? kKeyColumn : kPadColumn, y + 8, text.c_str(), picked ? kHead : ink);
            }
            continue;
        }
        if (line.value.empty() && menu.tab != kTabGame) {  // on the game tab commands line up with the settings
            centred_at(small, kRowLeft + width / 2, y + 8, line.label.c_str(), ink);
            continue;
        }
        draw_menu_text(small, fine_x(kRowLeft + 14), fine_y(y + 8), line.label.c_str(), ink);
        if (line.value.empty()) continue;
        const std::string value = chosen ? "< " + line.value + " >" : line.value;
        const int right = kRowLeft + width - 14 - (chosen ? 0 : 24);
        draw_menu_text(small, fine_x(right) - menu_text_width(value.c_str()), fine_y(y + 8), value.c_str(), ink);
    }
    if (menu.top > 0) arrow(fb, kBoxLeft + 13, kRowsTop + 8, false, kEdge);
    if (menu.top + shown < rows) arrow(fb, kBoxLeft + 13, kRowsTop + shown * kRowHeight - 16, true, kEdge);

    const int below = kRowsTop + kVisibleRows * kRowHeight;
    if (menu.tab == kTabGame) {
        const SlotText& slot = view.slots[static_cast<size_t>(settings.slot)];
        const int centre = kPreviewLeft + kPreviewWidth / 2;
        panel(fb, kPreviewLeft - 6, kPreviewTop - 6, kPreviewWidth + 12, kPreviewHeight + 80, kPanelLight, kEdgeDark);
        fb.fill_rect(kPreviewLeft, kPreviewTop, kPreviewWidth, kPreviewHeight, kShadow);
        if (slot.used) {
            centred_at(small, centre, kPreviewTop + kPreviewHeight + 10, slot.what.c_str(), kLit);
            centred_at(small, centre, kPreviewTop + kPreviewHeight + 30, slot.date.c_str(), kPlain);
            centred_at(small, centre, kPreviewTop + kPreviewHeight + 50, slot.time.c_str(), kPlain);
        } else {
            centred_at(small, centre, kPreviewTop + kPreviewHeight / 2 - 6, "EMPTY", kFaint);
        }
        if (view.two_slots) centred_at(small, kRowLeft + width / 2, kHintTop - 40, "SLOTS OF TWO AT ONCE", kHead);
        centred_at(small, kRowLeft + width / 2, kHintTop - 20,
                   (upper(view.keys[kBindSave]) + ": SAVE   " + upper(view.keys[kBindLoad]) + ": LOAD").c_str(), kFaint);
    } else if (menu.tab == kTabControls) {
        centred(small, below + 8, "COLUMNS: KEYBOARD, CONTROLLER", kHead);
        centred(small, below + 26, "F1 AND L3+R3 ALWAYS OPEN THE MENU", kFaint);
    } else if (menu.tab == kTabShaders) {
        if (menu.filter < 0) centred(small, kHintTop - 20, "DRAWN IN THIS ORDER, FROM THE TOP", kFaint);
    }
    centred(small, kHintTop + 4, hint_of(menu), kFaint);
}

void render_menu_signature(Framebuffer& sign) {
    const auto across = [](int x) { return x * kMenuSignWidth / kMenuWidth; };
    const auto down = [](int y) { return y * kMenuSignHeight / kMenuHeight; };
    sign.clear(kClear);
    draw_menu_text(sign, across(kBoxLeft), down(kBoxTop - 12), "(c) 2026 SeventySixx", kPlain);
    const char* version = "v" WS_VERSION;
    draw_menu_text(sign, across(kBoxLeft + kBoxWidth - 8) - menu_text_width(version), down(kBoxTop + kBoxHeight - 16),
                   version, kPlain);
}

void render_slot_warning(Framebuffer& small) {
    constexpr const char* kLines[2] = {"AUTO SLOT IS WRITTEN", "BY THE GAME"};
    const int x = fine_x(kPreviewLeft + kPreviewWidth / 2), y = fine_y(kPreviewTop + kPreviewHeight / 2);
    const int width = menu_text_width(kLines[0]) + 32;
    small.clear(kClear);
    panel(small, x - width / 2, y - 30, width, 60, kPanel, kBright);
    for (int i = 0; i < 2; ++i)
        draw_menu_text(small, x - menu_text_width(kLines[i]) / 2, y - 19 + 24 * i, kLines[i], kLit);
}

void render_notice(Framebuffer& small, const char* text) {
    const int width = menu_text_width(text) + 32, left = (small.width() - width) / 2, top = small.height() - 60;
    panel(small, left, top, width, 32, kPanel, kEdge);
    draw_menu_text(small, left + 16, top + 9, text, kLit);
}

MenuColour menu_colour(uint8_t index) {
    static constexpr MenuColour kColours[] = {
        {0, 0, 0, 0},         {0, 8, 12, 170},      {4, 30, 38, 245},    {10, 62, 74, 255},  {24, 214, 220, 255},
        {14, 112, 122, 255},  {235, 255, 255, 255}, {150, 224, 228, 255}, {92, 150, 158, 255},
        {0, 10, 16, 255},     {120, 244, 248, 255}, {60, 190, 205, 255},  {4, 30, 38, 90},    {10, 62, 74, 130},
        {218, 36, 72, 255}};  // the red of the controller's buttons, in the helmet help
    return kColours[index < std::size(kColours) ? index : 0];
}

void adjust_picture(std::vector<uint8_t>& rgba, int brightness, int contrast, int saturation) {
    if (saturation != 0)
        for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
            const int grey = (77 * rgba[i] + 150 * rgba[i + 1] + 29 * rgba[i + 2]) >> 8;
            for (size_t c = 0; c < 3; ++c)
                rgba[i + c] = static_cast<uint8_t>(
                    std::clamp(grey + (rgba[i + c] - grey) * (kMaxTone + saturation) / kMaxTone, 0, 255));
        }
    if (brightness == 0 && contrast == 0) return;
    std::array<uint8_t, 256> table{};
    for (int v = 0; v < 256; ++v)
        table[static_cast<size_t>(v)] = static_cast<uint8_t>(
            std::clamp((v - 128) * std::max(1000 + 25 * contrast, 0) / 1000 + 128 + 3 * brightness, 0, 255));
    for (size_t i = 0; i + 3 < rgba.size(); i += 4)
        for (size_t c = 0; c < 3; ++c) rgba[i + c] = table[rgba[i + c]];
}

std::string write_settings(const Settings& s, const Controls& c) {
    std::ostringstream out;
    out << "fullscreen " << s.fullscreen << "\nscale " << s.scale << "\ninteger_scale " << s.integer_scale
        << "\nwide_pixels " << s.wide_pixels << "\nwidescreen " << s.widescreen << "\nsmooth " << s.smooth << "\nvsync " << s.vsync << "\nbrightness_trim " << s.brightness
        << "\ncontrast_trim " << s.contrast << "\nsaturation_trim " << s.saturation << "\nmusic_volume " << s.music << "\neffects_volume " << s.effects
        << "\nmute " << s.mute << "\nalways_run " << c.fast
        << "\ntwo_pads " << c.two_pads << "\nslot " << s.slot << "\nautosave " << s.autosave
        << "\nvibration " << s.vibration << "\ncoop_hard " << s.coop_hard << "\nflash_hits " << s.flash_hits << "\ninfinite_lives " << s.infinite_lives << "\ninfinite_time " << s.infinite_time
        << "\ninfinite_diamonds " << s.infinite_diamonds << "\nmask_life " << s.mask_life << "\nkeep_items " << s.keep_items << "\ninvincible " << s.invincible << "\njump_hack " << s.jump_hack << "\ngame_speed " << s.game_speed << "\nmirror " << s.mirror << "\nsolid_players " << s.solid_players << "\ndead_zone " << s.dead_zone << "\nsee_through " << s.see_through
        << "\nshaders " << s.shaders.write() << "\n";
    for (size_t i = 0; i < kBinds; ++i)
        out << "key_" << kBindNames[i] << ' ' << s.keys[i] << "\npad_" << kBindNames[i] << ' ' << s.pads[i] << '\n';
    return out.str();
}

void read_settings(const std::string& text, Settings& s, Controls& c) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string name;
        if (!(words >> name)) continue;
        if (name == "shaders") {
            std::string chain;
            if (words >> chain) s.shaders = retrofx::Chain::parse(chain);
            continue;
        }
        int v = 0;
        if (!(words >> v)) continue;
        if (name == "fullscreen") s.fullscreen = v != 0;
        else if (name == "scale") s.scale = std::clamp(v, kMinScale, kMaxScale);
        else if (name == "integer_scale") s.integer_scale = v != 0;
        else if (name == "wide_pixels") s.wide_pixels = v != 0;
        else if (name == "widescreen") s.widescreen = v != 0;
        else if (name == "smooth") s.smooth = v != 0;
        else if (name == "vsync") s.vsync = v != 0;
        else if (name == "brightness_trim") s.brightness = std::clamp(v, -kMaxTone, kMaxTone);
        else if (name == "contrast_trim") s.contrast = std::clamp(v, -kMaxTone, kMaxTone);
        else if (name == "saturation_trim") s.saturation = std::clamp(v, -kMaxTone, kMaxTone);
        else if (name == "music_volume") s.music = std::clamp(v, 0, kMaxVolume);
        else if (name == "effects_volume") s.effects = std::clamp(v, 0, kMaxVolume);
        else if (name == "mute") s.mute = v != 0;
        else if (name == "always_run") c.fast = v != 0;
        else if (name == "two_pads") c.two_pads = v != 0;
        else if (name == "slot") s.slot = std::clamp(v, 0, kSlots - 1);
        else if (name == "autosave") s.autosave = v != 0;
        else if (name == "vibration") s.vibration = v != 0;
        else if (name == "coop_hard") s.coop_hard = v != 0;
        else if (name == "infinite_lives") s.infinite_lives = v != 0;
        else if (name == "infinite_time") s.infinite_time = v != 0;
        else if (name == "infinite_diamonds") s.infinite_diamonds = v != 0;
        else if (name == "mirror") s.mirror = v != 0;
        else if (name == "solid_players") s.solid_players = v != 0;
        else if (name == "keep_items") s.keep_items = v != 0;
        else if (name == "invincible") s.invincible = v != 0;
        else if (name == "jump_hack") s.jump_hack = std::clamp(v, 0, 2);
        else if (name == "game_speed") s.game_speed = std::clamp(v / 25 * 25, 50, 200);
        else if (name == "mask_life") s.mask_life = v != 0;
        else if (name == "flash_hits") s.flash_hits = v != 0;
        else if (name == "dead_zone") s.dead_zone = std::clamp(v, kMinDeadZone, kMaxDeadZone);
        else if (name == "see_through") s.see_through = v != 0;
        else
            for (size_t i = 0; i < kBinds; ++i) {
                if (name == std::string("key_") + kBindNames[i]) s.keys[i] = v;
                if (name == std::string("pad_") + kBindNames[i]) s.pads[i] = v;
            }
    }
}

}  // namespace ws
