#include "keyboard.hpp"
#include <cmath>
#include "gamepad.hpp"
#include <SDL2/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace xbe::video {
namespace {
// Headless runs replay complete button states. Each row contains elapsed
// milliseconds in decimal and a 16-bit button mask in hexadecimal.
struct Replay {
    std::ifstream file;
    uint32_t next = 0, state = 0, pending = 0;
    bool waiting = false;
    uint32_t sample(bool previous_read) {
        // A slow frame can cross both timestamps of a tap. Present each
        // changed state until a complete USB read before advancing.
        if (waiting && !previous_read) return state;
        waiting = false;
        while (file && SDL_TICKS_PASSED(SDL_GetTicks(), next)) {
            waiting = state != pending;
            state = pending;
            file >> std::dec >> next >> std::hex >> pending;
            if (waiting) break;
        }
        return state;
    }
};
}

kernel::GamepadReport poll_gamepad(bool previous_read) {
    static SDL_GameController* pad = nullptr;
    if (pad && !SDL_GameControllerGetAttached(pad)) {
        SDL_GameControllerClose(pad);
        pad = nullptr;
    }
    if (!pad && SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        for (int i = 0; i < SDL_NumJoysticks() && !pad; ++i)
            if (SDL_IsGameController(i)) pad = SDL_GameControllerOpen(i);
    }
    static const auto path = std::getenv("XXCL_PAD_REPLAY");
    static Replay replay{std::ifstream(path ? path : "")};
    const auto keys = keyboard().sample(previous_read);
    if (keyboard().visible()) return {0,20};
    uint32_t buttons = replay.sample(previous_read) | (keys & 0xffff);
    constexpr SDL_GameControllerButton bindings[] = {
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
        SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
        SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER
    };
    for (unsigned i=0; pad && i<std::size(bindings); ++i)
        if (SDL_GameControllerGetButton(pad,bindings[i])) buttons |= 1u << i;
    kernel::GamepadReport input{0,20,static_cast<uint8_t>(buttons)};
    for (unsigned i=0; i<8; ++i) input[4+i] = buttons & (256u<<i) ? 255 : 0;
    if (pad) {
        for (int i=0; i<2; ++i) {
            const auto axis = i ? SDL_CONTROLLER_AXIS_TRIGGERRIGHT : SDL_CONTROLLER_AXIS_TRIGGERLEFT;
            if (!input[10+i]) input[10+i] = std::max<int>(0,SDL_GameControllerGetAxis(pad,axis)) >> 7;
        }
    }
    for (int stick=0; stick<2; ++stick) {
        auto axis=[&](int offset) {
            return pad ? int(SDL_GameControllerGetAxis(pad,static_cast<SDL_GameControllerAxis>(stick*2+offset))) : 0;
        };
        const int x=axis(0), y=-axis(1);
        const double magnitude=std::hypot(x,y);
        constexpr double deadzone=4096;
        const double scale=magnitude<=deadzone ? 0 :
            std::min(1.0,(magnitude-deadzone)/(32767-deadzone))*32767/magnitude;
        for (int component=0;component<2;++component) {
            const int i=stick*2+component;
            const auto direction=(keys>>(16+2*i))&3;
            int16_t value=std::lround((component?y:x)*scale);
            if (direction) value=direction==1?-32768:direction==2?32767:0;
            std::memcpy(input.data()+12+2*i,&value,2);
        }
    }
    return input;
}
}
