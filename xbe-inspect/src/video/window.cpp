#include "keyboard.hpp"
#include "window.hpp"
#include "../kernel/apu.hpp"
#include "../kernel/nv2a.hpp"
#include "../kernel/nv2a_graphics.hpp"
#include <cstdlib>
#include <SDL2/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <string_view>

namespace xbe {
namespace video {

static SDL_Window* g_window = nullptr;
static SDL_Renderer* g_renderer = nullptr;
static auto g_last_frame = std::chrono::steady_clock::now();
static auto g_fps_sample_start = g_last_frame;
static uint32_t g_frames_in_sample = 0;
static float g_host_fps = 0.0f;
static float g_frame_time_ms = 0.0f;

namespace {

SDL_Texture* display = nullptr;
bool show_monitor = false;

void reset_display() {
    if (display) SDL_DestroyTexture(display);
    display = nullptr;
}

void present_guest_surface(const kernel::Nv2aFrame& frame, bool fresh) {
    if (frame.width && (fresh || !display)) {
        const int width = static_cast<int>(frame.width);
        const int height = static_cast<int>(frame.height);
        int old_width = 0, old_height = 0;
        if (display) SDL_QueryTexture(display, nullptr, nullptr, &old_width, &old_height);
        if (width != old_width || height != old_height) {
            reset_display();
            display = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888,
                                        SDL_TEXTUREACCESS_STREAMING, width, height);
            if (display) SDL_SetTextureBlendMode(display, SDL_BLENDMODE_NONE);
        }
        if (!display || SDL_UpdateTexture(display, nullptr, frame.pixels.data(), width * 4)) {
            std::fprintf(stderr, "[VIDEO] Guest texture upload failed: %s\n", SDL_GetError());
            reset_display();
            return;
        }
    }
    if (!display) return;
    if (SDL_RenderCopy(g_renderer, display, nullptr, nullptr)) {
        std::fprintf(stderr, "[VIDEO] Guest texture copy failed: %s\n", SDL_GetError());
        reset_display();
        return;
    }

    // Capture the actual renderer output before any host diagnostics.
    static const char* capture = std::getenv("XXCL_CAPTURE_FRAME");
    const auto threshold = [](const char* name) {
        const char* value = std::getenv(name);
        return value ? std::strtoull(value, nullptr, 10) : 0ULL;
    };
    static const uint64_t interval = threshold("XXCL_CAPTURE_INTERVAL");
    static uint64_t min_flip = threshold("XXCL_CAPTURE_FLIP");
    static const uint64_t min_draw = threshold("XXCL_CAPTURE_DRAW");
    static const bool nonblack = threshold("XXCL_CAPTURE_NONBLACK") != 0;
    if (fresh && capture && *capture && frame.flip >= min_flip &&
        frame.draws >= min_draw && (!nonblack ||
         std::any_of(frame.pixels.begin(), frame.pixels.end(), [](auto p) { return p & 0xFFFFFF; }))) {
        const auto filename = interval ? std::string(capture) + "." + std::to_string(frame.flip) + ".bmp"
                                       : std::string(capture);
        int width = 0, height = 0;
        SDL_GetRendererOutputSize(g_renderer, &width, &height);
        SDL_Surface* image = SDL_CreateRGBSurfaceWithFormat(0, width, height, 24, SDL_PIXELFORMAT_BGR24);
        if (!image || SDL_RenderReadPixels(g_renderer, nullptr, SDL_PIXELFORMAT_BGR24,
                                            image->pixels, image->pitch) || SDL_SaveBMP(image, filename.c_str())) {
            std::fprintf(stderr, "[VIDEO] Capture failed: %s\n", SDL_GetError());
        } else {
            std::printf("[VIDEO] Captured guest surface %dx%d at %s (flip %llu)\n",
                        width, height, filename.c_str(), static_cast<unsigned long long>(frame.flip));
        }
        SDL_FreeSurface(image);
        if (interval) min_flip = frame.flip + interval;
        else capture = nullptr;
    }
}

struct Glyph {
    char character;
    std::array<uint8_t, 7> rows;
};

constexpr std::array<Glyph, 39> glyphs = {{
    {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}},
    {'C', {15, 16, 16, 16, 16, 16, 15}}, {'D', {30, 17, 17, 17, 17, 17, 30}},
    {'E', {31, 16, 16, 30, 16, 16, 31}}, {'F', {31, 16, 16, 30, 16, 16, 16}},
    {'G', {15, 16, 16, 19, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
    {'I', {14, 4, 4, 4, 4, 4, 14}}, {'J', {7, 2, 2, 2, 2, 18, 12}},
    {'K', {17, 18, 20, 24, 20, 18, 17}}, {'L', {16, 16, 16, 16, 16, 16, 31}},
    {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 25, 21, 19, 17, 17, 17}},
    {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}},
    {'Q', {14, 17, 17, 17, 21, 18, 13}}, {'R', {30, 17, 17, 30, 20, 18, 17}},
    {'S', {15, 16, 16, 14, 1, 1, 30}}, {'T', {31, 4, 4, 4, 4, 4, 4}},
    {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}},
    {'W', {17, 17, 17, 21, 21, 21, 10}}, {'X', {17, 17, 10, 4, 10, 17, 17}},
    {'Y', {17, 17, 10, 4, 4, 4, 4}}, {'Z', {31, 1, 2, 4, 8, 16, 31}},
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}},
    {'2', {14, 17, 1, 2, 4, 8, 31}}, {'3', {30, 1, 1, 14, 1, 1, 30}},
    {'4', {2, 6, 10, 18, 31, 2, 2}}, {'5', {31, 16, 16, 30, 1, 1, 30}},
    {'6', {14, 16, 16, 30, 17, 17, 14}}, {'7', {31, 1, 2, 4, 8, 8, 8}},
    {'8', {14, 17, 17, 14, 17, 17, 14}}, {'9', {14, 17, 17, 15, 1, 1, 14}},
    {'.', {0, 0, 0, 0, 0, 4, 4}}, {'/', {1, 2, 2, 4, 8, 8, 16}},
    {':', {0, 4, 4, 0, 4, 4, 0}},
}};

void draw_text(int x, int y, std::string_view text, SDL_Color color) {
    constexpr int scale = 2;
    std::array<SDL_Rect, 1024> pixels{};
    int pixel_count = 0;
    for (char character : text) {
        const Glyph* glyph = nullptr;
        for (const auto& candidate : glyphs) {
            if (candidate.character == character) {
                glyph = &candidate;
                break;
            }
        }
        if (glyph) {
            for (int row = 0; row < 7; ++row) {
                for (int column = 0; column < 5; ++column) {
                    if ((glyph->rows[row] & (1u << (4 - column))) == 0) continue;
                    if (pixel_count == int(pixels.size())) return;
                    pixels[pixel_count++] = {
                        x + column * scale, y + row * scale, scale, scale
                    };
                }
            }
        }
        x += 12;
    }
    SDL_SetRenderDrawColor(g_renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRects(g_renderer, pixels.data(), pixel_count);
}

void draw_bindings() {
    const SDL_Color white{232,240,245,255}, mint{105,235,192,255}, muted{164,184,201,255};
    const SDL_Color dark{10,22,32,255};
    const auto box=[](SDL_Rect rect, SDL_Color color) {
        SDL_SetRenderDrawColor(g_renderer,color.r,color.g,color.b,color.a);
        SDL_RenderFillRect(g_renderer,&rect);
    };
    SDL_SetRenderDrawBlendMode(g_renderer,SDL_BLENDMODE_BLEND);
    box({0,0,640,480},{3,8,14,166});
    box({16,16,608,448},{10,22,32,252});
    box({16,16,5,42},mint);
    draw_text(34,30,"KEYBOARD   /   PORT 1",white);
    draw_text(474,30,"F2  CLOSE",mint);
    box({32,61,576,1},{52,77,90,255});
    const auto& map=keyboard();
    for (unsigned i=0;i<Keyboard::count;++i) {
        const int x=32+(i/12)*296, y=74+(i%12)*25;
        const bool active=i==map.selection();
        if (active) box({x,y,280,24},mint);
        else if (!(i%2)) box({x,y,280,24},{17,34,47,255});
        draw_text(x+8,y+5,map.action(i),active?dark:muted);
        const auto label=map.label(i);
        draw_text(x+272-12*int(label.size()),y+5,label,active?dark:white);
    }
    box({32,386,576,1},{52,77,90,255});
    draw_text(34,402,"ARROWS  MOVE    ENTER  BIND    F3  DEFAULTS",white);
    const auto message=map.message();
    draw_text(34,431,*message?message:"CHANGES SAVE AUTOMATICALLY",mint);
}

void render_frame(bool redraw) {
    if (!g_renderer) return;

    const auto now = std::chrono::steady_clock::now();
    g_frame_time_ms = std::chrono::duration<float, std::milli>(now - g_last_frame).count();
    g_last_frame = now;
    ++g_frames_in_sample;
    const auto sample_time = std::chrono::duration<float>(now - g_fps_sample_start).count();
    if (sample_time >= 1.0f) {
        g_host_fps = static_cast<float>(g_frames_in_sample) / sample_time;
        g_frames_in_sample = 0;
        g_fps_sample_start = now;
    }

    static kernel::Nv2aFrame frame;
    const bool fresh = kernel::nv2a_take_frame(frame);
    // The window keeps its front buffer between presents. A plain guest
    // texture is opaque and covers the entire output, so it needs no clear.
    if (!fresh && !redraw && display && !show_monitor && !keyboard().visible()) return;
    present_guest_surface(frame, fresh);
    if (!display) {
        SDL_SetRenderDrawColor(g_renderer, 8, 14, 20, 255);
        SDL_RenderClear(g_renderer);
    }
    if (keyboard().visible()) {
        draw_bindings();
        SDL_RenderPresent(g_renderer);
        return;
    }
    if (display && !show_monitor) {
        SDL_RenderPresent(g_renderer);
        return;
    }
    const auto dsp = xbe::kernel::apu_gp_dsp_debug_stats();
    const auto gpu = xbe::kernel::nv2a_debug_stats();
    char host_line[64];
    char dsp_line[64];
    char gpu_line[64];
    char gpu_status_line[64];
    std::snprintf(host_line, sizeof(host_line), "HOST FPS %5.1f MS %5.1f",
                  g_host_fps, g_frame_time_ms);
    std::snprintf(dsp_line, sizeof(dsp_line), "DSP %s PC %04X INS %06llu",
                  dsp.worker_running ? "RUN" : "STOP",
                  dsp.program_counter,
                  static_cast<unsigned long long>(dsp.instructions_executed));
    std::snprintf(gpu_line, sizeof(gpu_line), "GPU %s GET %06X PUT %06X",
                  gpu.worker_running ? "RUN" : "OFF",
                  gpu.fifo_get, gpu.fifo_put);
    std::snprintf(gpu_status_line, sizeof(gpu_status_line), "GPU PENDING %06llu STATUS %08X",
                  static_cast<unsigned long long>(gpu.pending_updates), gpu.fifo_status);

    SDL_SetRenderDrawBlendMode(g_renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_renderer, 8, 18, 26, 232);
    SDL_Rect panel{16, 16, 384, 124};
    SDL_RenderFillRect(g_renderer, &panel);
    SDL_SetRenderDrawColor(g_renderer, 48, 104, 126, 255);
    SDL_RenderDrawRect(g_renderer, &panel);

    draw_text(28, 26, "XXCL MONITOR", {100, 220, 196, 255});
    const SDL_Color text_color{218, 230, 234, 255};
    draw_text(28, 46, host_line, text_color);
    draw_text(28, 66, dsp_line, text_color);
    draw_text(28, 86, gpu_line, text_color);
    draw_text(28, 106, gpu_status_line, text_color);
    SDL_RenderPresent(g_renderer);
}

bool init_window(int width, int height, const char* title, bool controllers, Renderer mode) {
    if (SDL_Init(SDL_INIT_VIDEO | (controllers ? SDL_INIT_GAMECONTROLLER : 0)) < 0) {
        printf("[VIDEO] SDL_Init hatasi: %s\n", SDL_GetError());
        return false;
    }

    keyboard().load(keymap_path());
    g_window = SDL_CreateWindow(
        title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        width, height,
        SDL_WINDOW_SHOWN
    );

    if (!g_window) {
        printf("[VIDEO] Pencere olusturulamadi: %s\n", SDL_GetError());
        return false;
    }

    if (mode != Renderer::software) {
        g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
    }
    if (!g_renderer && mode != Renderer::accelerated) {
        g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    }
    // SDL compatibility layers may silently substitute a different backend.
    SDL_RendererInfo info{};
    if (g_renderer && (SDL_GetRendererInfo(g_renderer, &info) != 0 ||
        (mode == Renderer::accelerated && !(info.flags & SDL_RENDERER_ACCELERATED)) ||
        (mode == Renderer::software && !(info.flags & SDL_RENDERER_SOFTWARE)))) {
        SDL_DestroyRenderer(g_renderer);
        g_renderer = nullptr;
        SDL_SetError("İstenen SDL çizicisi kullanılamıyor");
    }
    if (!g_renderer) {
        std::fprintf(stderr, "[VIDEO] SDL çizicisi oluşturulamadı: %s. --renderer auto deneyin.\n", SDL_GetError());
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
        SDL_Quit();
        return false;
    }
    SDL_SetRenderDrawColor(g_renderer, 10, 10, 10, 255); // Koyu gri / siyah
    g_last_frame = std::chrono::steady_clock::now();
    g_fps_sample_start = g_last_frame;

    std::printf("[VIDEO] SDL presentation=%s (%s) driver=%s size=%dx%d\n", info.name,
                info.flags & SDL_RENDERER_ACCELERATED ? "accelerated" : "software",
                SDL_GetCurrentVideoDriver(), width, height);
    return true;
}

} // namespace

bool video_init_window(int width, int height, const char* title, Renderer renderer) {
    const char* keyboard_only = std::getenv("XXCL_KEYBOARD_ONLY");
    return init_window(width, height, title, !keyboard_only || std::string_view(keyboard_only) != "1", renderer);
}

// Standalone editor has no guest MMIO mappings or device workers.
int video_edit_controls() {
    if (!init_window(640, 480, "XXCL | Keyboard", false, Renderer::automatic)) return 1;
    std::printf("Keyboard settings: %s\n", keymap_path().c_str());
    auto& map=keyboard();
    map.show();
    bool quit=false;
    while (!quit && map.visible()) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) quit=true;
            map.event(e);
        }
        SDL_SetRenderDrawColor(g_renderer,8,14,20,255);
        SDL_RenderClear(g_renderer);
        draw_bindings();
        SDL_RenderPresent(g_renderer);
        SDL_Delay(16);
    }
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(g_window);
    SDL_Quit();
    return 0;
}

void video_poll_events() {
    bool redraw = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_RENDER_DEVICE_RESET) reset_display();
        if (e.type == SDL_WINDOWEVENT || e.type == SDL_RENDER_TARGETS_RESET) redraw = true;
        const bool editing = keyboard().visible();
        keyboard().event(e);
        if (editing != keyboard().visible()) redraw = true;
        if (!keyboard().visible() && e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_F1) {
            show_monitor = !show_monitor;
            redraw = true;
        }
        if (e.type == SDL_QUIT) {
            kernel::nv2a_stop_worker();
            xbe::kernel::apu_stop_worker();
            const auto stats = xbe::kernel::apu_gp_dsp_debug_stats();
            std::printf("[DEBUG] DSP instructions=%llu PC=0x%03X\n",
                        static_cast<unsigned long long>(stats.instructions_executed),
                        stats.program_counter);
            std::printf("[DEBUG] P[PC..PC+2]=%06X/%06X/%06X\n",
                        stats.program_words[0], stats.program_words[1],
                        stats.program_words[2]);
            const auto gpu = xbe::kernel::nv2a_debug_stats();
            std::printf("[DEBUG] GPU PFIFO DMA GET=%08X PUT=%08X STATUS=%08X PENDING=%llu LAST=%08X->%08X\n",
                        gpu.fifo_get, gpu.fifo_put, gpu.fifo_status,
                        static_cast<unsigned long long>(gpu.pending_updates),
                        gpu.last_pending_get, gpu.last_pending_put);
            std::printf("[DEBUG] GPU draws=%llu flips=%llu\n",
                        static_cast<unsigned long long>(gpu.draws),
                        static_cast<unsigned long long>(gpu.flips));
            printf("[VIDEO] Pencere kapatildi.\n");
            reset_display();
            SDL_DestroyRenderer(g_renderer);
            SDL_DestroyWindow(g_window);
            SDL_Quit();
            // Native guest threads may still be inside kernel services. Avoid
            // destroying shared static objects while those threads are live.
            std::_Exit(0);
        }
    }
    render_frame(redraw);
}

} // namespace video
} // namespace xbe
