#include "retrofx/filters.hpp"

#include "shaders.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace retrofx {
namespace {

struct Code {
    const char *id;
    std::span<const unsigned char> dxil;
    std::span<const unsigned char> spirv;
    int scale = -1;        // Of this pass, as Effect::scale; -1: the effect's own.
    bool original = false; // It also reads the picture the effect was given.
};

// A filter of several passes has an entry for each, in order.
#define RETROFX_CODE(id, file) {id, code::file##_dxil, code::file##_spirv}
#define RETROFX_PASS(id, file, scale, original) {id, code::file##_dxil, code::file##_spirv, scale, original}
const Code kCode[]{RETROFX_CODE("scale2x", scale2x),        RETROFX_CODE("composite", composite),
                   RETROFX_CODE("sharp", sharp_bilinear),   RETROFX_CODE("scanlines", scanlines),
                   RETROFX_CODE("lcd", lcd),                RETROFX_CODE("crt", crt_lottes),
                   RETROFX_CODE("mask", crt_mask),          RETROFX_CODE("aberration", aberration),
                   RETROFX_CODE("curved", curved_screen),
                   RETROFX_PASS("xbr", xbr_pass1, 1, false), RETROFX_PASS("xbr", xbr_pass2, 1, true),
                   RETROFX_PASS("xbr", xbr_pass3, 2, true),  RETROFX_PASS("xbr", xbr_pass4, 0, true)};
// Those a game starts by itself.
const Code kEvents[]{RETROFX_CODE("vhs", vhs_rewind)};
#undef RETROFX_CODE
#undef RETROFX_PASS

// The one filter that is no shader: it keeps a picture of its own and blends into it.
constexpr const char *kTrail = "persistence";

// The layout of the shaders' constants.
struct Uniforms {
    float source[2];
    float native[2];
    float output[2];
    float unused[2];
    float parameters[kMaxParameters];
};

struct Shader {
    SDL_GPUShader *shader = nullptr;
    SDL_GPURenderState *state = nullptr;
    int scale = 0;
    bool original = false;
    SDL_GPUTexture *bound = nullptr; // The second picture the state was made with.
};

struct Target {
    SDL_Texture *texture = nullptr;
    int width = 0;
    int height = 0;
};

} // namespace

struct Filters::State {
    SDL_Renderer *renderer = nullptr;
    SDL_GPUDevice *device = nullptr;
    std::vector<std::vector<Shader>> shaders; // By effect, its passes; none where one could not be made.
    SDL_GPUSampler *nearest = nullptr;        // For the second picture a pass reads.
    std::vector<Target> targets; // By pass.
    std::vector<Shader> events;  // As kEvents.
    Target event_target;
    Target kept;            // A copy of a picture that has no GPU texture of its own to read.
    Target trail;           // What still glows.
    Uint64 trail_at = 0;    // When it was last drawn.

    Shader load(const Code &code) const {
        Shader result;
        result.original = code.original;
        SDL_GPUShaderCreateInfo info{};
        const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
        if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
            info.format = SDL_GPU_SHADERFORMAT_SPIRV;
            info.code = code.spirv.data();
            info.code_size = code.spirv.size();
        } else if ((formats & SDL_GPU_SHADERFORMAT_DXIL) != 0) {
            info.format = SDL_GPU_SHADERFORMAT_DXIL;
            info.code = code.dxil.data();
            info.code_size = code.dxil.size();
        } else {
            return result;
        }
        info.entrypoint = "main";
        info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.num_samplers = code.original ? 2 : 1;
        info.num_uniform_buffers = 1;
        result.shader = SDL_CreateGPUShader(device, &info);
        if (result.shader != nullptr) {
            SDL_GPURenderStateCreateInfo state{};
            state.fragment_shader = result.shader;
            result.state = SDL_CreateGPURenderState(renderer, &state);
        }
        return result;
    }

    SDL_Texture *target(std::size_t pass, int width, int height) {
        if (targets.size() <= pass) {
            targets.resize(pass + 1);
        }
        return sized(targets[pass], width, height);
    }

    SDL_Texture *sized(Target &target, int width, int height) const {
        if (target.width != width || target.height != height) {
            SDL_DestroyTexture(target.texture);
            target = {SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                        SDL_TEXTUREACCESS_TARGET, width, height),
                      width, height};
            // A pass may carry numbers in the alpha channel: drawing it must not blend.
            SDL_SetTextureBlendMode(target.texture, SDL_BLENDMODE_NONE);
        }
        return target.texture;
    }

    // The GPU texture behind a picture. A format the card does not have (24-bit colour) has none:
    // such a picture is copied first. Null if neither works.
    SDL_GPUTexture *gpu_texture(SDL_Texture *picture, int width, int height) {
        const auto of = [](SDL_Texture *texture) {
            return static_cast<SDL_GPUTexture *>(SDL_GetPointerProperty(
                SDL_GetTextureProperties(texture), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        };
        if (SDL_GPUTexture *own = of(picture)) {
            return own;
        }
        if (sized(kept, width, height) == nullptr) {
            return nullptr;
        }
        SDL_SetRenderTarget(renderer, kept.texture);
        SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_NEAREST);
        SDL_RenderTexture(renderer, picture, nullptr, nullptr);
        return of(kept.texture);
    }

    // SDL 3.4 takes the second picture only when a render state is made (changing it later came
    // after), so the state is made again when the picture is another.
    bool bind(Shader &shader, SDL_GPUTexture *picture) const {
        if (shader.bound == picture && shader.state != nullptr) {
            return true;
        }
        const SDL_GPUTextureSamplerBinding binding{picture, nearest};
        SDL_GPURenderStateCreateInfo state{};
        state.fragment_shader = shader.shader;
        state.num_sampler_bindings = 1;
        state.sampler_bindings = &binding;
        SDL_DestroyGPURenderState(shader.state);
        shader.state = SDL_CreateGPURenderState(renderer, &state);
        shader.bound = picture;
        return shader.state != nullptr;
    }

    void release(std::vector<Shader> &made) const {
        for (const Shader &shader : made) {
            SDL_DestroyGPURenderState(shader.state);
            if (shader.shader != nullptr) {
                SDL_ReleaseGPUShader(device, shader.shader);
            }
        }
        made.clear();
    }

    // What was there fades by half every `half_life` milliseconds, whatever the display's rate,
    // and the new picture is laid over it, the brighter of the two winning. Null if the renderer
    // cannot blend so.
    SDL_Texture *persist(SDL_Texture *picture, int width, int height, float half_life) {
        const bool fresh = trail.width != width || trail.height != height;
        if (sized(trail, width, height) == nullptr) {
            return nullptr;
        }
        const SDL_BlendMode take_away = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_REV_SUBTRACT,
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
        const SDL_BlendMode brighter = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM,
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_MAXIMUM);
        const Uint64 now = SDL_GetTicksNS();
        const float passed = static_cast<float>(now - trail_at) / 1.0e6F;
        trail_at = now;
        const float left = fresh ? 0.0F : std::exp2(-passed / std::max(half_life, 1.0F));

        SDL_SetRenderTarget(renderer, trail.texture);
        SDL_BlendMode draw_before = SDL_BLENDMODE_NONE;
        SDL_GetRenderDrawBlendMode(renderer, &draw_before);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_MOD);
        SDL_SetRenderDrawColorFloat(renderer, left, left, left, 1.0F);
        SDL_RenderFillRect(renderer, nullptr);
        // One step more, or rounding would leave the faintest ghosts for ever.
        bool able = SDL_SetRenderDrawBlendMode(renderer, take_away);
        SDL_SetRenderDrawColor(renderer, 1, 1, 1, SDL_ALPHA_OPAQUE);
        SDL_RenderFillRect(renderer, nullptr);
        SDL_SetRenderDrawBlendMode(renderer, draw_before);

        SDL_BlendMode before = SDL_BLENDMODE_NONE;
        SDL_GetTextureBlendMode(picture, &before);
        able = SDL_SetTextureBlendMode(picture, brighter) && able;
        SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_NEAREST);
        SDL_RenderTexture(renderer, picture, nullptr, nullptr);
        SDL_SetTextureBlendMode(picture, before);
        return able ? trail.texture : nullptr;
    }
};

Filters::Filters(SDL_Renderer *renderer) : state_(std::make_unique<State>()) {
    state_->renderer = renderer;
    state_->device = SDL_GetGPURendererDevice(renderer);
    if (state_->device == nullptr) {
        return;
    }
    SDL_GPUSamplerCreateInfo sampling{};
    sampling.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampling.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampling.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    state_->nearest = SDL_CreateGPUSampler(state_->device, &sampling);
    for (const Effect &effect : effects()) {
        std::vector<Shader> passes;
        bool whole = true;
        for (const Code &code : kCode) {
            if (std::strcmp(code.id, effect.id) == 0) {
                passes.push_back(state_->load(code));
                passes.back().scale = code.scale < 0 ? effect.scale : code.scale;
                whole = whole && passes.back().state != nullptr;
            }
        }
        if ((passes.empty() || !whole) && std::strcmp(effect.id, kTrail) != 0) {
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "retrofx: no %s filter: %s", effect.id,
                        SDL_GetError());
        }
        if (!whole) {
            state_->release(passes);
        }
        state_->shaders.push_back(std::move(passes));
    }
    for (const Code &code : kEvents) {
        state_->events.push_back(state_->load(code));
        if (state_->events.back().state == nullptr) {
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "retrofx: no %s effect: %s", code.id,
                        SDL_GetError());
        }
    }
}

Filters::~Filters() {
    for (const Target &target : state_->targets) {
        SDL_DestroyTexture(target.texture);
    }
    SDL_DestroyTexture(state_->event_target.texture);
    SDL_DestroyTexture(state_->kept.texture);
    SDL_DestroyTexture(state_->trail.texture);
    for (std::vector<Shader> &passes : state_->shaders) {
        state_->release(passes);
    }
    state_->release(state_->events);
    if (state_->nearest != nullptr) {
        SDL_ReleaseGPUSampler(state_->device, state_->nearest);
    }
}

bool Filters::available() const {
    return std::any_of(state_->shaders.begin(), state_->shaders.end(),
                       [](const std::vector<Shader> &passes) { return !passes.empty(); });
}

SDL_Texture *Filters::apply(SDL_Texture *source, int shown_width, int shown_height,
                            const Chain &chain) {
    if (!available() || !chain.active() || shown_width <= 0 || shown_height <= 0) {
        return source;
    }
    float native_width = 0;
    float native_height = 0;
    SDL_GetTextureSize(source, &native_width, &native_height);
    SDL_Renderer *renderer = state_->renderer;
    SDL_Texture *const previous = SDL_GetRenderTarget(renderer);
    SDL_ScaleMode source_mode = SDL_SCALEMODE_NEAREST;
    SDL_GetTextureScaleMode(source, &source_mode);
    SDL_BlendMode source_blend = SDL_BLENDMODE_NONE;
    SDL_GetTextureBlendMode(source, &source_blend);
    SDL_SetTextureBlendMode(source, SDL_BLENDMODE_NONE);

    SDL_Texture *picture = source;
    int width = static_cast<int>(native_width);
    int height = static_cast<int>(native_height);
    bool shown_size = false; // Once a pass works at the size shown, the later ones do too.
    std::size_t used = 0;
    for (const Item &item : chain.items()) {
        const Effect &effect = effects()[static_cast<std::size_t>(item.effect)];
        std::vector<Shader> &passes = state_->shaders[static_cast<std::size_t>(item.effect)];
        const bool trail = std::strcmp(effect.id, kTrail) == 0;
        if (!item.enabled || (!trail && passes.empty())) {
            continue;
        }
        const auto size_of = [&](int scale) {
            shown_size = shown_size || scale == 0;
            return std::pair{
                shown_size ? shown_width : std::max(width, static_cast<int>(native_width) * scale),
                shown_size ? shown_height : std::max(height, static_cast<int>(native_height) * scale)};
        };
        if (trail) {
            const auto [next_width, next_height] = size_of(effect.scale);
            if (SDL_Texture *glow =
                    state_->persist(picture, next_width, next_height, item.values[0])) {
                picture = glow;
                width = next_width;
                height = next_height;
            }
            continue;
        }
        SDL_GPUTexture *original = nullptr; // What a later pass reads again.
        if (std::any_of(passes.begin(), passes.end(),
                        [](const Shader &shader) { return shader.original; })) {
            original = state_->gpu_texture(picture, width, height);
            if (original == nullptr) {
                continue;
            }
        }
        for (Shader &shader : passes) {
            const auto [next_width, next_height] = size_of(shader.scale);
            SDL_Texture *target = state_->target(used++, next_width, next_height);
            if (target == nullptr) {
                break;
            }
            Uniforms uniforms{{static_cast<float>(width), static_cast<float>(height)},
                              {native_width, native_height},
                              {static_cast<float>(next_width), static_cast<float>(next_height)},
                              {},
                              {}};
            std::copy(item.values.begin(), item.values.end(), uniforms.parameters);
            SDL_SetRenderTarget(renderer, target);
            SDL_SetTextureScaleMode(picture,
                                    effect.linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
            if (shader.original && !state_->bind(shader, original)) {
                break;
            }
            SDL_SetGPURenderStateFragmentUniforms(shader.state, 0, &uniforms, sizeof uniforms);
            SDL_SetGPURenderState(renderer, shader.state);
            SDL_RenderTexture(renderer, picture, nullptr, nullptr);
            SDL_SetGPURenderState(renderer, nullptr);
            picture = target;
            width = next_width;
            height = next_height;
        }
    }
    SDL_SetTextureScaleMode(source, source_mode);
    SDL_SetTextureBlendMode(source, source_blend);
    if (picture != source) {
        // What did not reach the size shown is enlarged in whole pixels.
        SDL_SetTextureScaleMode(picture, SDL_SCALEMODE_NEAREST);
    }
    SDL_SetRenderTarget(renderer, previous);
    return picture;
}

SDL_Texture *Filters::apply_effect(std::string_view id, SDL_Texture *source, int shown_width,
                                   int shown_height, std::span<const float> parameters) {
    if (shown_width <= 0 || shown_height <= 0) {
        return source;
    }
    for (std::size_t i = 0; i < state_->events.size(); ++i) {
        const Shader &shader = state_->events[i];
        if (id != kEvents[i].id || shader.state == nullptr) {
            continue;
        }
        SDL_Texture *target = state_->sized(state_->event_target, shown_width, shown_height);
        if (target == nullptr) {
            break;
        }
        float width = 0;
        float height = 0;
        SDL_GetTextureSize(source, &width, &height);
        Uniforms uniforms{{width, height},
                          {width, height},
                          {static_cast<float>(shown_width), static_cast<float>(shown_height)},
                          {},
                          {}};
        std::copy_n(parameters.begin(),
                    std::min(parameters.size(), static_cast<std::size_t>(kMaxParameters)),
                    uniforms.parameters);
        SDL_Renderer *renderer = state_->renderer;
        SDL_Texture *const previous = SDL_GetRenderTarget(renderer);
        SDL_ScaleMode mode = SDL_SCALEMODE_NEAREST;
        SDL_GetTextureScaleMode(source, &mode);
        SDL_SetRenderTarget(renderer, target);
        SDL_SetTextureScaleMode(source, SDL_SCALEMODE_NEAREST);
        SDL_SetGPURenderStateFragmentUniforms(shader.state, 0, &uniforms, sizeof uniforms);
        SDL_SetGPURenderState(renderer, shader.state);
        SDL_RenderTexture(renderer, source, nullptr, nullptr);
        SDL_SetGPURenderState(renderer, nullptr);
        SDL_SetTextureScaleMode(source, mode);
        SDL_SetRenderTarget(renderer, previous);
        return target;
    }
    return source;
}

} // namespace retrofx
