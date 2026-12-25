#include "keyboard.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace xbe::video {
namespace {
struct Binding { const char* action; SDL_Scancode key; };
// The low 16 bits use XID button order, followed by the two stick pairs.
constexpr Binding defaults[] = {
    {"DPAD UP",SDL_SCANCODE_UP}, {"DPAD DOWN",SDL_SCANCODE_DOWN},
    {"DPAD LEFT",SDL_SCANCODE_LEFT}, {"DPAD RIGHT",SDL_SCANCODE_RIGHT},
    {"START",SDL_SCANCODE_RETURN}, {"BACK",SDL_SCANCODE_BACKSPACE},
    {"LS CLICK",SDL_SCANCODE_LSHIFT}, {"RS CLICK",SDL_SCANCODE_RSHIFT},
    {"A",SDL_SCANCODE_Z}, {"B",SDL_SCANCODE_X}, {"X",SDL_SCANCODE_C}, {"Y",SDL_SCANCODE_V},
    {"BLACK",SDL_SCANCODE_1}, {"WHITE",SDL_SCANCODE_2},
    {"L TRIGGER",SDL_SCANCODE_Q}, {"R TRIGGER",SDL_SCANCODE_E},
    {"LS LEFT",SDL_SCANCODE_A}, {"LS RIGHT",SDL_SCANCODE_D},
    {"LS DOWN",SDL_SCANCODE_S}, {"LS UP",SDL_SCANCODE_W},
    {"RS LEFT",SDL_SCANCODE_J}, {"RS RIGHT",SDL_SCANCODE_L},
    {"RS DOWN",SDL_SCANCODE_K}, {"RS UP",SDL_SCANCODE_I}
};
static_assert(std::size(defaults)==Keyboard::count);
bool reserved(SDL_Scancode key) {
    return key==SDL_SCANCODE_UNKNOWN || key==SDL_SCANCODE_F1 || key==SDL_SCANCODE_F2 ||
           key==SDL_SCANCODE_ESCAPE || !*SDL_GetScancodeName(key);
}
}

Keyboard& keyboard() {
    static Keyboard instance;
    return instance;
}

std::filesystem::path keymap_path() {
    if (auto file=std::getenv("XXCL_KEYMAP"); file && *file) return file;
    if (auto config=std::getenv("XDG_CONFIG_HOME"); config && *config)
        return std::filesystem::path(config)/"xxcl/keyboard.ini";
    if (auto home=std::getenv("HOME"); home && *home)
        return std::filesystem::path(home)/".config/xxcl/keyboard.ini";
    return {};
}

Keyboard::Keyboard() {
    for (unsigned i=0;i<count;++i) keys[i]=defaults[i].key;
}

const char* Keyboard::action(unsigned index) const { return defaults[index].action; }

std::string Keyboard::label(unsigned index) const {
    if (capturing && selected==index) return "PRESS KEY";
    const auto code=keys[index];
    std::string name=SDL_GetKeyName(SDL_GetKeyFromScancode(code));
    for (char& c:name) c=std::toupper(static_cast<unsigned char>(c));
    if (name=="RETURN") return "ENTER";
    if (name=="LEFT SHIFT") return "L SHIFT";
    if (name=="RIGHT SHIFT") return "R SHIFT";
    if (name=="LEFT CTRL") return "L CTRL";
    if (name=="RIGHT CTRL") return "R CTRL";
    if (name.empty() || name.size()>11 || name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ./")!=std::string::npos)
        return "SCAN "+std::to_string(code);
    return name;
}

void Keyboard::load(const std::filesystem::path& path) {
    *this=Keyboard{};
    file=path;
    std::ifstream in(file);
    if (!in) return;
    auto candidate=keys;
    std::string line;
    while (std::getline(in,line)) {
        if (line.empty() || line[0]=='#') continue;
        auto pos=line.find('=');
        unsigned i=0;
        while (i<count && line.substr(0,pos)!=action(i)) ++i;
        auto code=pos==std::string::npos ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(line.c_str()+pos+1);
        if (i==count || reserved(code)) {
            notice="INVALID KEYMAP / USING DEFAULTS";
            return;
        }
        candidate[i]=code;
    }
    for (auto code:candidate) if (std::count(candidate.begin(),candidate.end(),code)>1) {
        notice="DUPLICATE KEY / USING DEFAULTS";
        return;
    }
    if (!in.bad()) keys=candidate;
}

bool Keyboard::save() const {
    if (file.empty()) return false;
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(),ec);
    if (ec) return false;
    std::string temp=file.string()+".XXXXXX";
    int fd=mkstemp(temp.data());
    if (fd<0) return false;
    std::string content;
    for (unsigned i=0;i<count;++i) {
        content+=action(i);
        content+='=';
        content+=SDL_GetScancodeName(keys[i]);
        content+='\n';
    }
    const bool written=write(fd,content.data(),content.size())==static_cast<ssize_t>(content.size());
    if (close(fd)==0 && written && !std::rename(temp.c_str(),file.c_str())) return true;
    unlink(temp.c_str());
    return false;
}

void Keyboard::clear_keys() {
    held = issued = 0;
    pending.fill(0);
}

void Keyboard::event(const SDL_Event& e) {
    if (e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST) {
        clear_keys();
        capturing=false;
        notice="";
        return;
    }
    if ((e.type!=SDL_KEYDOWN && e.type!=SDL_KEYUP) || e.key.repeat) return;
    const auto key=e.key.keysym.scancode;
    const auto it=std::find(keys.begin(),keys.end(),key);
    const uint32_t bit=it==keys.end()?0:1u<<(it-keys.begin());
    const bool down = e.type == SDL_KEYDOWN;
    if (down && (key==SDL_SCANCODE_F2 || (open && key==SDL_SCANCODE_ESCAPE && !capturing))) {
        clear_keys();
        open=!open;
        capturing=false;
        if (!open) notice="";
        return;
    }
    if (!open) {
        if (!bit || bool(held & bit) == down) return;
        held ^= bit;
        // Key transitions alternate. Keep at most two taps per action,
        // dropping a press/release pair on overflow to preserve final state.
        auto& edges = pending[it - keys.begin()];
        if (++edges > 4) edges -= 2;
        return;
    }
    if (!down) return;
    notice="";
    if (capturing) {
        if (key==SDL_SCANCODE_ESCAPE) { capturing=false; return; }
        if (reserved(key)) { notice="RESERVED KEY / TRY ANOTHER"; return; }
        if (it!=keys.end()) std::swap(*it,keys[selected]);
        else keys[selected]=key;
        capturing=false;
        notice=!save()?"SAVE FAILED / SESSION ONLY":bit && it!=keys.begin()+selected?"KEYS SWAPPED AND SAVED":"SAVED";
        return;
    }
    switch (key) {
    case SDL_SCANCODE_UP: selected=(selected+count-1)%count; break;
    case SDL_SCANCODE_DOWN: selected=(selected+1)%count; break;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_RIGHT: selected=(selected+count/2)%count; break;
    case SDL_SCANCODE_RETURN: capturing=true; notice="PRESS A KEY / ESC CANCELS"; break;
    case SDL_SCANCODE_F3:
        for (unsigned i=0;i<count;++i) keys[i]=defaults[i].key;
        notice=save()?"DEFAULTS SAVED":"SAVE FAILED / SESSION ONLY";
        break;
    default: break;
    }
}

uint32_t Keyboard::sample(bool previous_read) {
    uint32_t result = held;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t bit = 1u << i;
        auto& edges = pending[i];
        if (previous_read && (issued & bit)) --edges;
        if (!edges) {
            issued &= ~bit;
            continue;
        }
        // An even number of pending transitions starts opposite the final
        // held state. Repeat that first edge until a USB report is delivered.
        if (!(edges & 1)) result ^= bit;
        issued |= bit;
    }
    return result;
}
}
