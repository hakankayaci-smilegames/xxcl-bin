#include "ohci.hpp"
#include "physical_memory.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

namespace xbe::kernel {
namespace {
// USB0 has a read-only guest view for write trapping and a writable host
// alias so frame updates never open the register page to guest writes.
uint32_t* regs;
constexpr unsigned control=1, command=2, status=3, enable=4, disable=5,
    hcca=6, control_head=8, frame=15, hub_a=18, port=21;
constexpr uint32_t done_irq=2, sof_irq=4, change_irq=64, master=1u<<31;
constexpr uint32_t connected=1, enabled=2, power=256, changed=1<<16, reset_done=1<<20;
bool trace;
uint32_t done_head;
uint8_t address, configuration;
// MMIO writes can run in a guest thread's signal handler. Only the frame
// loop may change the device's control-transfer state.
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> port_reset_pending{false};
struct Setup {
    uint8_t type, request;
    uint16_t value, index, length;
};
static_assert(sizeof(Setup)==8);
Setup setup{};

uint32_t load(unsigned index) { return __atomic_load_n(regs+index, __ATOMIC_ACQUIRE); }
void store(unsigned index, uint32_t value) { __atomic_store_n(regs+index, value, __ATOMIC_RELEASE); }
void raise(uint32_t bits) { __atomic_fetch_or(regs+status, bits, __ATOMIC_RELEASE); }

constexpr uint8_t device[] = {18,1,0x10,1,0,0,0,64,0x5e,4,0x89,2,0x21,1,0,0,0,1};
constexpr uint8_t config[] = {
    9,2,32,0,1,1,0,0x80,50, 9,4,0,0,2,0x58,0x42,0,0,
    7,5,0x82,3,32,0,4, 7,5,2,3,32,0,4
};
constexpr uint8_t xid[] = {16,0x42,0,1,1,2,20,6,255,255,255,255,255,255,255,255};

int reply(std::span<uint8_t> buffer, const GamepadReport& input) {
    auto copy = [&](std::span<const uint8_t> data) {
        const size_t n = std::min({data.size(), buffer.size(), size_t(setup.length)});
        std::copy_n(data.begin(), n, buffer.begin());
        return int(n);
    };
    if (setup.type == 0x80 && setup.request == 6) {
        if (setup.value == 0x100) return copy(device);
        if (setup.value == 0x200) return copy(config);
    }
    if (setup.type == 0xc1 && setup.request == 6 && setup.value == 0x4200) return copy(xid);
    if (setup.type == 0xa1 && setup.request == 1) return copy(input);
    if (setup.type == 0xc1 && setup.request == 1 &&
        (setup.value == 0x100 || setup.value == 0x200)) {
        GamepadReport caps;
        caps.fill(255);
        caps[0] = 0;
        caps[1] = setup.value == 0x100 ? 20 : 6;
        return copy({caps.data(), caps[1]});
    }
    if (setup.type == 0x80 && setup.request == 8 && setup.length && !buffer.empty()) {
        buffer[0] = configuration;
        return 1;
    }
    return -1;
}

// Return the number of bytes transferred, or -1 to stall the endpoint.
int transfer(unsigned endpoint, unsigned pid, std::span<uint8_t> data, const GamepadReport& input) {
    if (endpoint == 2 && configuration) {
        if (pid == 1 && data.size() == 6) return 6; // No host rumble yet.
        if (pid != 2) return -1;
        static GamepadReport previous{};
        if (trace && input != previous) {
            std::fprintf(stderr,"[USB] interrupt IN buttons=%02x A=%u B=%u frame=%u\n",
                         input[2],input[4],input[5],load(frame));
            previous = input;
        }
        const auto n = std::min(data.size(), input.size());
        std::copy_n(input.begin(), n, data.begin());
        return n;
    }
    if (endpoint) return -1;
    if (!pid) {
        if (data.size() != sizeof(Setup)) return -1;
        std::memcpy(&setup, data.data(), sizeof(setup));
        if (trace) std::fprintf(stderr,"[USB] setup %02x %02x %04x %04x %u\n",
            setup.type,setup.request,setup.value,setup.index,setup.length);
        return sizeof(Setup);
    }
    if (data.empty()) {
        if (setup.type == 0 && setup.request == 5 && setup.value < 128) address = setup.value;
        else if (setup.type == 0 && setup.request == 9 && setup.value <= 1) configuration = setup.value;
        else if (!(setup.type & 128) && !(setup.type == 0x21 && setup.request == 9)) return -1;
        return 0;
    }
    if (pid == 2) return reply(data, input);
    return pid == 1 && setup.type == 0x21 && setup.request == 9 ? int(data.size()) : -1;
}

uint32_t* descriptor(const GuestDmaAccess& dma, uint32_t ptr) {
    if (!ptr || (ptr & 15)) return nullptr;
    return reinterpret_cast<uint32_t*>(dma.physical(ptr,16).data());
}

// One general TD per endpoint per frame. Leave malformed chains untouched.
void walk(const GuestDmaAccess& dma, uint32_t ptr, const GamepadReport& input, bool& input_read) {
    for (unsigned budget=128; ptr && budget; --budget) {
        auto* ed = descriptor(dma,ptr);
        if (!ed) return;
        ptr = ed[3] & ~15u;
        const uint32_t flags=ed[0], head=ed[2] & ~15u;
        if ((flags & 0xc000) || (flags & 127) != address || (ed[2]&1) ||
            head == (ed[1]&~15u)) continue;
        auto* td = descriptor(dma,head);
        if (!td) continue;
        const uint32_t next=td[2]&~15u, cbp=td[1], end=td[3];
        if (next == head || !descriptor(dma,next)) continue;
        const unsigned direction=(flags>>11)&3;
        const unsigned pid=direction ? direction : (td[0]>>19)&3;
        if (cbp && (end < cbp || end-cbp >= 64)) continue;
        auto data = dma.physical(cbp,cbp ? end-cbp+1 : 0);
        if (cbp && data.empty()) continue;
        const unsigned endpoint = (flags >> 7) & 15;
        const int n = transfer(endpoint,pid,data,input);
        const bool short_packet = n >= 0 && size_t(n)<data.size();
        const unsigned cc = n < 0 ? 4 : short_packet && !(td[0] & (1<<18)) ? 9 : 0;
        // Retire a button transition only after the entire report has been
        // written. Descriptor requests and failed transfers don't consume it.
        if (!cc && pid == 2 && n == int(input.size()) &&
            (endpoint == 2 || (endpoint == 0 && setup.type == 0xa1 && setup.request == 1)))
            input_read = true;
        if (trace && (cc || !((flags>>7)&15)))
            std::fprintf(stderr,"[USB] TD %08x pid=%u size=%zu actual=%d cc=%u\n",head,pid,data.size(),n,cc);
        if (n >= 0) td[1] = short_packet ? cbp+n : 0;
        const uint32_t toggle = td[0] & (1<<25) ? (td[0]>>23)&2 : ed[2]&2;
        td[0] = (td[0]&0x03ffffff) | (cc<<28);
        td[2] = done_head;
        done_head = head;
        ed[2] = next | (cc ? 1 : toggle^2);
    }
}
}

bool ohci_init() {
    int fd = memfd_create("xxcl-usb", MFD_CLOEXEC);
    if (fd < 0) return false;
    bool ok = ftruncate(fd,0x10000)==0;
    if (ok) ok = mmap(reinterpret_cast<void*>(usb0),0x10000,PROT_READ|PROT_WRITE,
                     MAP_SHARED|MAP_FIXED_NOREPLACE,fd,0)!=MAP_FAILED;
    if (ok) regs = static_cast<uint32_t*>(mmap(nullptr,4096,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0));
    close(fd);
    if (!ok || regs == MAP_FAILED || mprotect(reinterpret_cast<void*>(usb0),4096,PROT_READ)) return false;
    trace = std::getenv("XXCL_TRACE_USB") != nullptr;
    store(0,0x10);
    store(hub_a,0x204); // Four always-powered ports
    store(port,power);
    return true;
}

void ohci_write(uint32_t offset, uint32_t prior) {
    const unsigned reg = offset/4;
    const uint32_t value = load(reg);
    switch (reg) {
    case command:
        store(command,(value|prior)&6);
        if (value & 1) {
            store(control,0); store(status,0); store(enable,0); store(disable,0);
            store(hcca,0); store(frame,0); store(port,power);
        }
        break;
    case status: store(status,prior & ~value); break;
    case enable: store(enable,prior|value); store(disable,prior|value); break;
    case disable: store(enable,prior & ~value); store(disable,prior & ~value); break;
    case port: {
        uint32_t state=prior & ~(value & 0x1f0000);
        if (value & 1) state &= ~enabled;
        if ((value & 2) && (state & connected)) state |= enabled;
        if ((value & 16) && (state & connected)) {
            port_reset_pending.store(true, std::memory_order_release);
            state |= enabled | reset_done;
            raise(change_irq);
        }
        store(port,state);
        break;
    }
    }
}

unsigned OhciClock::due(Time now) {
    using namespace std::chrono;
    if (now < next_frame) return 0;
    const auto frames = duration_cast<milliseconds>(now - next_frame).count() + 1;
    next_frame += milliseconds(frames);
    // Bound catch-up to one complete rotation of the periodic HCCA list.
    return std::min<int64_t>(frames, 32);
}

OhciFrame ohci_frame(const GamepadReport& input) {
    const uint32_t ctl=load(control);
    if ((ctl&0xc0)!=0x80) return {};
    const auto base=load(hcca);
    if (!base || (base & 255)) return {};
    GuestDmaAccess dma;
    auto* table=reinterpret_cast<uint32_t*>(dma.physical(base,256).data());
    if (!table) return {};
    const bool attaching = !(load(port)&connected);
    if (port_reset_pending.exchange(false, std::memory_order_acquire) || attaching) {
        address=configuration=0;
        setup={};
    }
    if (attaching) {
        done_head=0;
        store(port,power|connected|changed);
        raise(change_irq);
        if (trace) std::fprintf(stderr,"[USB] attached hcca=%08x enable=%08x\n",base,load(enable));
    }
    const auto number=(load(frame)+1)&65535;
    store(frame,number);
    table[32]=number;
    raise(sof_irq | (!number ? 32 : 0));
    OhciFrame result;
    if (load(port)&enabled) {
        if (ctl&16) walk(dma,load(control_head),input,result.input_read);
        if (ctl&4) walk(dma,table[number&31],input,result.input_read);
    }
    if (done_head && !(load(status)&done_irq)) {
        table[33]=done_head | ((load(status)&load(enable)) ? 1 : 0);
        done_head=0;
        raise(done_irq);
    }
    result.irq = (load(enable)&master) && (load(enable)&load(status));
    return result;
}
}
