#include "../src/video/window.hpp"
#include "../src/video/keyboard.hpp"
#include "../src/video/gamepad.hpp"
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s, %s\n",__LINE__,#x,SDL_GetError()); std::abort(); } } while (0)

int main() {
    char folder[]="/tmp/xxcl-keyboard-XXXXXX";
    CHECK(mkdtemp(folder));
    const auto config=std::filesystem::path(folder)/"test.ini";
    CHECK(!setenv("XXCL_KEYMAP",config.c_str(),1));
    CHECK(!setenv("XXCL_KEYBOARD_ONLY","1",1));
    const char* title = "Yarış 🏁 — XXCL test";
    CHECK(xbe::video::video_init_window(640, 480, title));
    SDL_Event event{};
    CHECK(SDL_PeepEvents(&event, 1, SDL_PEEKEVENT, SDL_WINDOWEVENT, SDL_WINDOWEVENT) == 1);
    auto* window = SDL_GetWindowFromID(event.window.windowID);
    CHECK(window && !std::strcmp(SDL_GetWindowTitle(window), title));
    CHECK(SDL_WasInit(SDL_INIT_VIDEO));
    CHECK(!SDL_WasInit(SDL_INIT_JOYSTICK|SDL_INIT_GAMECONTROLLER));
    char path[] = "/tmp/xxcl-pad-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd != -1);
    // Both transitions are already due when SDL samples the first time.
    CHECK(dprintf(fd,"0 0110\n0 0\n")>0);
    close(fd);
    CHECK(!setenv("XXCL_PAD_REPLAY",path,1));
    auto state = xbe::video::poll_gamepad();
    unlink(path);
    CHECK(!state[0] && state[1]==20 && state[2]==16 && state[4]==255);
    CHECK(xbe::video::poll_gamepad(false) == state);
    state = xbe::video::poll_gamepad();
    CHECK(!state[2] && !state[4]);
    auto& kb=xbe::video::keyboard();
    kb.load(config);
    auto key=[&](SDL_Scancode code, bool down=true) {
        SDL_Event e{};
        e.type=down?SDL_KEYDOWN:SDL_KEYUP;
        e.key.keysym.scancode=code;
        kb.event(e);
    };
    auto tap=[&](SDL_Scancode code) {key(code); key(code,false);};
    tap(SDL_SCANCODE_RETURN);
    CHECK(xbe::video::poll_gamepad()[2]==16);
    CHECK(!xbe::video::poll_gamepad()[2]);
    // A press and release between polls must both survive until USB reads
    // them, even when the next press arrives before the previous release.
    tap(SDL_SCANCODE_DOWN);
    for (int i=0;i<8;++i) CHECK(xbe::video::poll_gamepad(false)[2]==2);
    tap(SDL_SCANCODE_DOWN);
    CHECK(!xbe::video::poll_gamepad(true)[2]);
    CHECK(!xbe::video::poll_gamepad(false)[2]);
    CHECK(xbe::video::poll_gamepad(true)[2]==2);
    CHECK(!xbe::video::poll_gamepad(true)[2]);
    CHECK(!xbe::video::poll_gamepad(true)[2]); // Guest has read the second release.
    // Several refreshes with no guest must not leave the key held after
    // queue overflow. Independent actions can still arrive together.
    for (int i=0;i<8;++i) tap(SDL_SCANCODE_DOWN);
    tap(SDL_SCANCODE_LEFT);
    CHECK(xbe::video::poll_gamepad(false)[2]==6);
    CHECK(!xbe::video::poll_gamepad(true)[2]);
    CHECK(xbe::video::poll_gamepad(true)[2]==2);
    CHECK(!xbe::video::poll_gamepad(true)[2]);
    key(SDL_SCANCODE_Z);
    CHECK(xbe::video::poll_gamepad()[4]==255 && xbe::video::poll_gamepad()[4]==255);
    SDL_Event focus{};
    focus.type=SDL_WINDOWEVENT;
    focus.window.event=SDL_WINDOWEVENT_FOCUS_LOST;
    kb.event(focus);
    CHECK(!xbe::video::poll_gamepad()[4]);
    key(SDL_SCANCODE_W);
    key(SDL_SCANCODE_E);
    auto axes=xbe::video::poll_gamepad();
    CHECK(axes[11]==255 && axes[14]==255 && axes[15]==127);
    key(SDL_SCANCODE_S);
    CHECK(!xbe::video::poll_gamepad()[15]);
    tap(SDL_SCANCODE_F2);
    CHECK(kb.visible() && !xbe::video::poll_gamepad()[11]);
    tap(SDL_SCANCODE_RETURN);
    tap(SDL_SCANCODE_F1);
    CHECK(!std::filesystem::exists(config));
    tap(SDL_SCANCODE_ESCAPE);
    tap(SDL_SCANCODE_RETURN);
    tap(SDL_SCANCODE_Z);
    CHECK(std::filesystem::exists(config));
    tap(SDL_SCANCODE_F2);
    kb.load(config);
    tap(SDL_SCANCODE_Z);
    CHECK(xbe::video::poll_gamepad()[2]==1);
    tap(SDL_SCANCODE_UP);
    CHECK(xbe::video::poll_gamepad()[4]==255);
    tap(SDL_SCANCODE_F2);
    tap(SDL_SCANCODE_RIGHT);
    CHECK(kb.selection()==12);
    tap(SDL_SCANCODE_RETURN);
    tap(SDL_SCANCODE_SPACE);
    tap(SDL_SCANCODE_ESCAPE);
    tap(SDL_SCANCODE_SPACE);
    CHECK(xbe::video::poll_gamepad()[8]==255);
    tap(SDL_SCANCODE_F2);
    tap(SDL_SCANCODE_F3);
    kb.load(config);
    tap(SDL_SCANCODE_UP);
    CHECK(xbe::video::poll_gamepad()[2]==1);
    CHECK(!SDL_WasInit(SDL_INIT_JOYSTICK|SDL_INIT_GAMECONTROLLER));
    SDL_Quit();
    CHECK(!unsetenv("XXCL_KEYBOARD_ONLY"));
    CHECK(xbe::video::video_init_window());
    CHECK(SDL_WasInit(SDL_INIT_GAMECONTROLLER));
#if SDL_VERSION_ATLEAST(2,0,14)
    int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,15,0);
    CHECK(index >= 0);
    SDL_Joystick* pad = SDL_JoystickOpen(index);
    CHECK(pad);
    CHECK(!SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_DPAD_RIGHT,1));
    CHECK(!SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_B,1));
    CHECK(!SDL_JoystickSetVirtualAxis(pad,SDL_CONTROLLER_AXIS_LEFTY,-12345));
    SDL_JoystickUpdate();
    state = xbe::video::poll_gamepad();
    int16_t y;
    std::memcpy(&y,state.data()+14,2);
    CHECK(state[2]==8 && state[5]==255 && y>9400 && y<9500);
    SDL_JoystickClose(pad);
    CHECK(!SDL_JoystickDetachVirtual(index));
    SDL_JoystickUpdate();
    state = xbe::video::poll_gamepad();
    CHECK(!state[2] && !state[5]);
#endif
    SDL_Quit();
    CHECK(!SDL_Init(SDL_INIT_EVENTS));
    SDL_Event close{};
    close.type=SDL_KEYDOWN;
    close.key.keysym.scancode=SDL_SCANCODE_ESCAPE;
    CHECK(SDL_PushEvent(&close)==1);
    CHECK(!xbe::video::video_edit_controls());
    std::filesystem::remove_all(folder);
}
