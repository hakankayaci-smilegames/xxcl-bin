#include "../src/kernel/ohci.hpp"
#include "../src/kernel/physical_memory.hpp"
#include "../src/kernel/mmio.hpp"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

using namespace xbe::kernel;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x); std::abort(); } } while (0)

int main() {
    using namespace std::chrono;
    const auto start = steady_clock::time_point{};
    OhciClock clock(start);
    CHECK(clock.due(start) == 1);
    CHECK(clock.due(start + microseconds(999)) == 0);
    CHECK(clock.due(start + microseconds(16999)) == 16);
    CHECK(clock.next() == start + milliseconds(17));
    CHECK(clock.due(start + seconds(1)) == 32);
    CHECK(clock.due(start + seconds(1)) == 0);
    CHECK(clock.next() == start + milliseconds(1001));
    struct sigaction action{};
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = [](int, siginfo_t* info, void* raw) {
        if (!mmio_handle_write_fault(reinterpret_cast<uintptr_t>(info->si_addr),static_cast<ucontext_t*>(raw))) _exit(2);
    };
    CHECK(!sigaction(SIGSEGV,&action,nullptr));
    action.sa_sigaction = [](int, siginfo_t*, void* raw) {
        if (!mmio_complete_write(static_cast<ucontext_t*>(raw))) _exit(3);
    };
    CHECK(!sigaction(SIGTRAP,&action,nullptr));
    CHECK(ohci_init());
    auto* r=reinterpret_cast<volatile uint32_t*>(usb0);
    alignas(4096) uint32_t ram[1024]{};
    auto base=physical_memory_register(ram,sizeof(ram),4096,0,0);
    CHECK(base && r[0]==0x10 && (r[18]&255)==4);
    GamepadReport input{0,20,16,0,255};
    r[2]=1;
    CHECK(r[2]==0);
    r[1]=0x94;
    r[4]=0x80000000;
    r[4]=0x42;
    r[6]=base+4096;
    CHECK(!ohci_frame(input).irq && r[15]==0);
    r[6]=base;
    CHECK(ohci_frame(input).irq && (r[21]&0x10001)==0x10001 && ram[32]==1);
    r[21]=0x10000;
    r[3]=64;
    CHECK(!ohci_frame(input).irq);
    r[21]=16;
    CHECK(ohci_frame(input).irq && (r[21]&0x10003)==3 && (r[21]&0x100000));
    r[21]=0x100000;
    r[3]=64;
    auto* ed=ram+64;
    auto* td=ram+68;
    auto* data=reinterpret_cast<uint8_t*>(ram+128);
    r[8]=base+256;
    auto submit=[&](unsigned pid,unsigned bytes) {
        ed[1]=base+288;
        ed[2]=base+272;
        td[0]=0xf0040000 | (pid<<19);
        td[1]=bytes ? base+512 : 0;
        td[2]=ed[1];
        td[3]=bytes ? td[1]+bytes-1 : 0;
        r[2]=2;
        const auto frame = ohci_frame(input);
        CHECK(frame.irq && frame.input_read == (pid == 2 && bytes == 20));
        CHECK((ram[33]&~1u)==base+272 && (ed[2]&~15u)==ed[1] && !td[2]);
        r[3]=2;
        ram[33]=0;
    };
    auto request=[&](std::array<uint8_t,8> setup) {
        std::memcpy(data,setup.data(),8);
        submit(0,8);
        CHECK(!(td[0]>>28));
    };
    request({128,6,0,1,0,0,8,0});
    submit(2,8);
    CHECK(data[0]==18 && data[1]==1 && data[7]==64 && td[1]==0);
    submit(1,0);
    request({0,5,1});
    submit(2,0);
    ed[0]=1;
    request({128,6,0,2,0,0,64});
    submit(2,64);
    CHECK(data[0]==9 && data[14]==0x58 && td[1]==base+544 && !(td[0]>>28));
    submit(1,0);
    request({0,9,1});
    submit(2,0);
    request({0xc1,6,0,0x42,0,0,16});
    submit(2,16);
    CHECK(data[1]==0x42 && data[6]==20 && data[7]==6);
    submit(1,0);
    request({0xa1,1,0,1,0,0,20});
    submit(2,20);
    CHECK(!std::memcmp(data,input.data(),20));
    submit(1,0);
    r[8]=0;
    for (int i=0;i<32;++i) ram[i]=base+256;
    ed[0]=1|(2<<7)|(2<<11);
    submit(2,8); // A truncated IN must not retire a transition.
    submit(2,20);
    CHECK(!std::memcmp(data,input.data(),20));
    // A transfer extending one byte past the allocation must stay queued.
    ed[2]=base+272;
    td[0]=0xf0000000;
    td[1]=base+4096-19;
    td[2]=ed[1];
    td[3]=base+4096;
    ram[1023]=0x12345678;
    const auto invalid = ohci_frame(input);
    CHECK(!invalid.irq && !invalid.input_read && ed[2]==base+272 && td[0]==0xf0000000);
    CHECK(ram[1023]==0x12345678 && !ram[33]);
    r[5]=2;
    CHECK(!(r[4]&2));
    td[1]=base+512;
    td[3]=base+531;
    // Empty slots do not acknowledge a queued button. Simulate a late host
    // refresh with one interrupt IN TD scheduled every eighth USB frame.
    for (unsigned i=0; i<32; ++i) ram[i] = 0;
    ram[(r[15]+8)&31] = base+256;
    for (unsigned i=0; i<7; ++i) CHECK(!ohci_frame(input).input_read);
    const auto applied = ohci_frame(input);
    CHECK(!applied.irq && applied.input_read && (r[3]&2));
    r[4]=2;
    CHECK(ohci_frame(input).irq);
    r[3]=2;
    ram[33]=0;
    // A port reset returns the same device to address zero, even if the
    // guest acknowledges the reset change before the next USB frame.
    r[21]=16;
    CHECK((r[21]&0x100003)==0x100003 && (r[3]&64));
    r[21]=0x100000;
    r[3]=64;
    for (unsigned i=0; i<32; ++i) ram[i] = 0;
    r[8]=base+256;
    ed[0]=0;
    request({0,5,2});
    submit(2,0);
    ed[0]=2;
    request({128,8,0,0,0,0,1});
    submit(2,1);
    CHECK(!data[0] && !(td[0]>>28));
    submit(1,0);
    request({0,9,1});
    submit(2,0);
    r[8]=0;
    ram[(r[15]+1)&31]=base+256;
    ed[0]=2|(2<<7)|(2<<11);
    submit(2,20);
    CHECK(!std::memcmp(data,input.data(),20));
    CHECK(physical_memory_unregister(ram));
    CHECK(!ohci_frame(input).irq);
}
