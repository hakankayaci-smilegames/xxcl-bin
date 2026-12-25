#pragma once
#include <SDL2/SDL.h>
#include <array>
#include <filesystem>
#include <string>

namespace xbe::video {
class Keyboard {
public:
    static constexpr unsigned count = 24;
    Keyboard();
    void load(const std::filesystem::path& path);
    void event(const SDL_Event& e);
    uint32_t sample(bool previous_read);
    void show() { open=true; clear_keys(); }
    bool visible() const { return open; }
    unsigned selection() const { return selected; }
    const char* action(unsigned index) const;
    std::string label(unsigned index) const;
    const char* message() const { return notice; }
private:
    using Keys = std::array<SDL_Scancode,count>;
    Keys keys;
    std::filesystem::path file;
    unsigned selected = 0;
    bool open = false, capturing = false;
    uint32_t held = 0, issued = 0;
    std::array<uint8_t, count> pending{};
    void clear_keys();
    const char* notice = "";
    bool save() const;
};
Keyboard& keyboard();
std::filesystem::path keymap_path();
}
