#include "../mods/server_net_safety/server_net_safety.cpp"

#include <atomic>
#include <cassert>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

namespace fixture {
std::atomic<int> poolInFlight{0};
std::atomic<int> maxPoolInFlight{0};
std::atomic<int> allocCalls{0};
std::atomic<int> freeCalls{0};
std::array<std::uint8_t, 64> sharedBuf{};
std::atomic<int> decryptCalls{0};

void UpdateMax(std::atomic<int>& target, int value) {
    int prev = target.load();
    while (prev < value && !target.compare_exchange_weak(prev, value)) {}
}

void* __cdecl FakeAlloc(std::uint32_t size) {
    const int cur = poolInFlight.fetch_add(1) + 1;
    UpdateMax(maxPoolInFlight, cur);
    ++allocCalls;
    void* p = HeapAlloc(GetProcessHeap(), 0, size ? size : 16);
    poolInFlight.fetch_sub(1);
    return p;
}

void __cdecl FakeFree(void* p) {
    const int cur = poolInFlight.fetch_add(1) + 1;
    UpdateMax(maxPoolInFlight, cur);
    ++freeCalls;
    if (p) HeapFree(GetProcessHeap(), 0, p);
    poolInFlight.fetch_sub(1);
}

int __fastcall FakeDecrypt(
    void*, void*, std::uint32_t a1, std::uint32_t, const std::uint8_t* src, std::uint8_t* dst) {
    ++decryptCalls;
    assert(dst != sharedBuf.data());
    std::memcpy(dst, src, a1);
    return static_cast<int>(a1);
}
} // namespace fixture

int main() {
    g_origAlloc = &fixture::FakeAlloc;
    g_origFree = &fixture::FakeFree;
    g_origDecrypt65 = reinterpret_cast<DecryptFn>(&fixture::FakeDecrypt);
    g_origDecrypt66 = reinterpret_cast<DecryptFn>(&fixture::FakeDecrypt);
    g_sharedDecryptBuf = fixture::sharedBuf.data();

    constexpr int kThreads = 8;
    constexpr int kIters = 200;
    std::vector<std::thread> workers;
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([t]() {
            for (int i = 0; i < kIters; ++i) {
                void* p = GuardedAllocSendBuffer(256);
                assert(p != nullptr);
                GuardedFreeSendBuffer(p);

                std::uint8_t src[16]{};
                src[0] = static_cast<std::uint8_t>(0x10 + t);
                src[1] = static_cast<std::uint8_t>(i & 0xFF);
                const int len = (i & 1)
                    ? GuardedDecrypt65(nullptr, nullptr, 16, 0, src, g_sharedDecryptBuf)
                    : GuardedDecrypt66(nullptr, nullptr, 16, 0, src, g_sharedDecryptBuf);
                assert(len == 16);

                struct Frame { std::uint8_t* slot; std::uint8_t pad[0x1C - sizeof(std::uint8_t*)]; };
                Frame frame{};
                frame.slot = g_sharedDecryptBuf;
                Registers regs{};
                regs.ebp = reinterpret_cast<std::uintptr_t>(&frame) + 0x1C;
                PatchRecvClientBufferPointer(&regs);
                assert(frame.slot != g_sharedDecryptBuf);
                assert(frame.slot[0] == src[0] && frame.slot[1] == src[1]);
            }
        });
    }
    for (auto& w : workers) w.join();

    for (auto b : fixture::sharedBuf) assert(b == 0);
    assert(fixture::maxPoolInFlight.load() == 1);
    assert(fixture::allocCalls.load() == kThreads * kIters);
    assert(fixture::freeCalls.load() == kThreads * kIters);
    assert(fixture::decryptCalls.load() == kThreads * kIters);
    std::cout << "SERVER NET SAFETY PASSED: send pool serialized across " << kThreads
              << " threads and Agent decrypt buffers isolated per worker thread\n";
    return 0;
}
