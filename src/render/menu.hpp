// The F1 menu: its state, how it reacts to the keys and the mouse, and how it looks. It is the port's own screen, not
// one of the original's. No SDL: the platform feeds it keys and positions and carries out what changes.
#pragma once

#include <array>
#include <vector>
#include <cstdint>
#include <string>

#include "render/framebuffer.hpp"
#include "retrofx/chain.hpp"
#include "sim/controls.hpp"

namespace ws {

// What the player can bind, a key and a controller button each. Run, jump and power are the original's buttons A, B
// and C; the second jump and the menu are extras. The menu also always opens
// with F1 and with both sticks pressed, so that it cannot be lost.
enum BindAction {
    kBindUp, kBindDown, kBindLeft, kBindRight, kBindRun, kBindJump, kBindJump2, kBindPower, kBindStart,
    kBindRewind, kBindSave, kBindLoad, kBindMenu, kBinds
};

// Codes of controller buttons are SDL's; the triggers, which SDL has as axes, follow them.
inline constexpr int kPadLeftTrigger = 100, kPadRightTrigger = 101;
inline constexpr int kUnbound = -1;

inline constexpr int kSaveSlots = 5;                // the player's own
inline constexpr int kAutoSlot = kSaveSlots;        // and the one written at each level start
inline constexpr int kSlots = kSaveSlots + 1;

// What the menu can change; the controller settings are the original's own (sim/controls.hpp).
struct Settings {
    bool fullscreen = false;
    int scale = 3;              // of the window, kMinScale..kMaxScale
    bool integer_scale = false;  // false: the picture fills the window as far as its shape allows
    bool wide_pixels = false;   // shown at 4:3, as on a television
    bool widescreen = true;     // a picture 400 wide, with more of the level to either side; not as the original
    bool smooth = false;
    bool vsync = true;
    int brightness = 0;  // of the game's picture, -kMaxTone..kMaxTone
    int contrast = 0;
    int saturation = 0;
    int music = 10, effects = 10;  // volumes, 0..kMaxVolume
    bool mute = false;
    int slot = 0;  // the one saved to and loaded from, 0..kAutoSlot
    bool autosave = true;
    bool vibration = true;
    bool coop_hard = true;  // two at once: creatures faster and with a blow more
    bool flash_hits = true;  // creatures light up for a moment when struck
    // World::Hacks
    bool infinite_lives = false, infinite_time = false, infinite_diamonds = false, mask_life = false;
    bool keep_items = false, invincible = false;
    bool mirror = false;  // levels shown left to right, left and right swapped with them
    bool solid_players = false;  // two together are solid to each other
    int jump_hack = 0;     // World::Hacks::Jump
    int game_speed = 100;  // of the play itself, per cent: 50 to 200 by 25; menus, cards and sound keep their pace
    int dead_zone = 35;  // of the left stick, in hundredths of its travel
    // SDL scancodes: the arrows, X, Z, Space, C, Return, Backspace, F5, F9, none.
    std::array<int, kBinds> keys{82, 81, 80, 79, 27, 29, 44, 6, 40, 42, 62, 66, kUnbound};
    // SDL buttons: the d-pad, West, South, none, East, Start, the left shoulder, none, none, none.
    std::array<int, kBinds> pads{11, 12, 13, 14, 2, 0, kUnbound, 1, 6, 9, kUnbound, kUnbound, kUnbound};
    retrofx::Chain shaders;    // all off
    bool see_through = false;  // the menu's background on the shaders tab
};

inline constexpr int kMinScale = 1, kMaxScale = 6, kMaxVolume = 10;
inline constexpr int kMaxTone = 20;
// What the menu's 0 stands for, in the same steps.
inline constexpr int kBaseBrightness = -5, kBaseContrast = -8;

// Brightness (3 levels of 255 a step), contrast (2.5% a step, round the middle grey) and saturation (5% a step, round
// each pixel's own grey: kMaxTone below is black and white, kMaxTone above twice the colour) of an RGBA picture.
void adjust_picture(std::vector<uint8_t>& rgba, int brightness, int contrast, int saturation = 0);

inline constexpr int kMinDeadZone = 5, kMaxDeadZone = 90, kDeadZoneStep = 5;

enum MenuTab { kTabGame, kTabVideo, kTabAudio, kTabControls, kTabShaders, kTabHacks, kMenuTabs };

// The row above the first: the tabs themselves, where left and right change tab.
inline constexpr int kRowTabs = -1;

struct Menu {
    bool open = false;
    int tab = kTabGame;
    int row = 0;       // or kRowTabs
    int top = 0;       // the first row shown, when they do not all fit
    int filter = -1;   // on the shaders tab: the place in the chain whose page is open, -1 = the list
    int binding = -1;  // waiting for a key or button: action, or action + kBinds for the controller's
    int column = 0;    // along a binding's row (key, button) or a filter's (check box, down, up, options)
};

enum class MenuKey { kUp, kDown, kLeft, kRight, kAccept, kBack, kPreviousTab, kNextTab, kMoveUp, kMoveDown };

// What the caller has to do besides applying the settings.
enum class MenuAction { kNone, kClose, kTitle, kQuit, kSave, kLoad };

// What the menu shows and the platform knows.
struct SlotText {
    bool used = false;
    std::string what, date, time;
};

struct MenuView {
    std::array<SlotText, kSlots> slots;
    bool two_slots = false;  // the slots shown are those of two playing together
    std::array<std::string, kBinds> keys, pads;  // the names of what is bound
};

// Rows that can be chosen as the menu stands.
int menu_rows(const Menu& menu);
void menu_open(Menu& menu);
// The game tab with the cursor on the slot: where a save that the slot refuses sends the player.
void menu_show_slot(Menu& menu);
MenuAction menu_key(Menu& menu, Settings& settings, Controls& controls, MenuKey key);
// The key or button the menu was waiting for (`binding`); kUnbound leaves the action without. The same code is taken
// from any other action of that device.
void menu_bind(Menu& menu, Settings& settings, int code);
// The pointer at (x, y) of the menu's picture: the row under it is chosen.
void menu_point(Menu& menu, const Settings& settings, int x, int y);
// A click there: a tab is shown, a value goes on (back with the left half of its row, or `backwards`).
MenuAction menu_click(Menu& menu, Settings& settings, Controls& controls, int x, int y, bool backwards);

// The menu's own picture, finer than the game's; the pointer's positions are in its pixels.
inline constexpr int kMenuWidth = 640, kMenuHeight = 448;
// What is written inside the box lies on a finer picture over that one, so that it is three quarters the size of the
// tabs' names with its letters still whole.
inline constexpr int kMenuSmallWidth = 856, kMenuSmallHeight = 600;

// The signature and the version lie on a finer picture still, to be three quarters of the size of the box's text.
inline constexpr int kMenuSignWidth = 1141, kMenuSignHeight = 800;

// Where the logo goes, straddling the top edge of the box, in the game's pixels.
inline constexpr int kMenuLogoWidth = 132, kMenuLogoHeight = 54, kMenuLogoTop = 4;

// The picture of the chosen save slot, in the menu's pixels, drawn over the menu by the caller.
inline constexpr int kPreviewLeft = 368, kPreviewTop = 176, kPreviewWidth = 224, kPreviewHeight = 156;

// Draws the menu over two cleared pictures, `small` to be laid over `fb`; index 0 is what shows the game behind.
void render_menu(Framebuffer& fb, Framebuffer& small, const Menu& menu, const Settings& settings, const Controls& controls,
                 const MenuView& view);
// The signature above the box, at its left, and the version inside it, at the foot's right.
void render_menu_signature(Framebuffer& sign);
// A short message at the foot of the picture, on the finer layer.
void render_notice(Framebuffer& small, const char* text);
// Why the automatic slot was not saved to, on a finer layer of its own, over the slot's picture.
void render_slot_warning(Framebuffer& small);
// The colour of an index of that picture, with its opacity.
struct MenuColour {
    uint8_t r, g, b, a;
};
MenuColour menu_colour(uint8_t index);

// The settings as lines of "name value"; what it does not know or cannot read is left as it was.
std::string write_settings(const Settings& settings, const Controls& controls);
void read_settings(const std::string& text, Settings& settings, Controls& controls);

}  // namespace ws
