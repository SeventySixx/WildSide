// The F1 menu: its state, how it reacts to the keys and the mouse, and how it looks. It is the port's own screen, not
// one of the original's. No SDL: the platform feeds it keys and positions and carries out what changes.
#pragma once

#include <cstdint>
#include <string>

#include "render/framebuffer.hpp"
#include "sim/controls.hpp"

namespace ws {

// What the menu can change; the controller settings are the original's own (sim/controls.hpp).
struct Settings {
    bool fullscreen = false;
    int scale = 3;              // of the window, kMinScale..kMaxScale
    bool integer_scale = true;  // otherwise the picture fills the window
    bool wide_pixels = false;   // shown at 4:3, as on a television
    bool smooth = false;
    bool vsync = true;
    int volume = 10;  // 0..kMaxVolume
    bool mute = false;
};

inline constexpr int kMinScale = 1, kMaxScale = 6, kMaxVolume = 10;

enum MenuTab { kTabGame, kTabVideo, kTabAudio, kTabControls, kTabShaders, kTabMods, kMenuTabs };

struct Menu {
    bool open = false;
    int tab = kTabGame;
    int row = 0;
};

enum class MenuKey { kUp, kDown, kLeft, kRight, kAccept, kBack, kPreviousTab, kNextTab };

// What the caller has to do besides applying the settings.
enum class MenuAction { kNone, kClose, kTitle, kQuit };

// Rows of a tab that can be chosen.
int menu_rows(int tab);
void menu_open(Menu& menu);
MenuAction menu_key(Menu& menu, Settings& settings, Controls& controls, MenuKey key);
// The pointer at (x, y) of the menu's picture: the row under it is chosen.
void menu_point(Menu& menu, int x, int y);
// A click there: a tab is shown, a value goes on (back with the left half of its row, or `backwards`).
MenuAction menu_click(Menu& menu, Settings& settings, Controls& controls, int x, int y, bool backwards);

// The menu's own picture, finer than the game's; the pointer's positions are in its pixels.
inline constexpr int kMenuWidth = 640, kMenuHeight = 448;
// What is written inside the box lies on a finer picture over that one, so that it is three quarters the size of the
// tabs' names with its letters still whole.
inline constexpr int kMenuSmallWidth = 856, kMenuSmallHeight = 600;

// Where the logo goes, straddling the top edge of the box, in the game's pixels.
inline constexpr int kMenuLogoWidth = 132, kMenuLogoHeight = 54, kMenuLogoTop = 4;

// Draws the menu over two cleared pictures, `small` to be laid over `fb`; index 0 is what shows the game behind.
void render_menu(Framebuffer& fb, Framebuffer& small, const Menu& menu, const Settings& settings, const Controls& controls);
// The colour of an index of that picture, with its opacity.
struct MenuColour {
    uint8_t r, g, b, a;
};
MenuColour menu_colour(uint8_t index);

// The settings as lines of "name value"; what it does not know or cannot read is left as it was.
std::string write_settings(const Settings& settings, const Controls& controls);
void read_settings(const std::string& text, Settings& settings, Controls& controls);

}  // namespace ws
