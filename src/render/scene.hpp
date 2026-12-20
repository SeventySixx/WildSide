// Draws the current world state into an indexed framebuffer. Reads the world, never mutates it.
#pragma once

#include "render/framebuffer.hpp"
#include "render/placeholder.hpp"
#include "sim/world.hpp"

namespace ws {

void render_scene(Framebuffer& fb, const SceneAssets& assets, const World& world);

}  // namespace ws
