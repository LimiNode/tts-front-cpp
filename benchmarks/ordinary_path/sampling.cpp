#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <vector>
#include <windows.h>

namespace {
HANDLE target = nullptr;
std::atomic<bool> running{false};
std::thread worker;
std::vector<std::uintptr_t> addresses;
} // namespace

void sampling_stop();

// Research-only PC sampler. No system-wide tracing and no production instrumentation.
void sampling_start() {
    if (!DuplicateHandle(GetCurrentProcess(),
                         GetCurrentThread(),
                         GetCurrentProcess(),
                         &target,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT,
                         FALSE,
                         0))
        throw std::runtime_error("cannot duplicate sampling target");
    addresses.reserve(100000);
    running = true;
    worker = std::thread([] {
        while (running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL;
            // Never allocate or symbolize while the measured thread is suspended.
            if (SuspendThread(target) == static_cast<DWORD>(-1))
                continue;
            const bool captured = GetThreadContext(target, &context) != FALSE;
            ResumeThread(target);
            if (captured)
                addresses.push_back(static_cast<std::uintptr_t>(context.Rip));
        }
    });
    std::atexit([] {
        if (worker.joinable())
            sampling_stop();
    });
}
void sampling_stop() {
    running = false;
    worker.join();
    CloseHandle(target);
    std::ofstream output("sampling.csv");
    output << "module,rva\n";
    for (const auto address : addresses) {
        HMODULE module = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCSTR>(address),
                                &module))
            continue;
        char path[MAX_PATH]{};
        GetModuleFileNameA(module, path, MAX_PATH);
        output << path << ",0x" << std::hex << address - reinterpret_cast<std::uintptr_t>(module)
               << '\n';
    }
}
