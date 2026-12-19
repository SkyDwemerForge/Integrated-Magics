#include "UI/IconDecodeWorker.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <mutex>
#include <thread>
#include <utility>

namespace IntegratedMagic::IconDecodeWorker {
    namespace {
        struct State {
            std::mutex mutex;
            std::condition_variable wake;
            std::deque<Request> queue;
            std::vector<Result> results;
            bool started{false};
        };

        // Allocated once and never freed: a static object would be destroyed at exit while the detached worker may
        // still wait on its condition variable (research R9).
        State& GetState() {
            static auto* s = new State;
            return *s;
        }

        bool ReadFileBytes(const std::string& path, std::vector<std::uint8_t>& out) {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f) return false;
            const auto size = f.tellg();
            if (size <= 0) return false;
            out.resize(static_cast<std::size_t>(size));
            f.seekg(0);
            return static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), size));
        }

        void WorkerLoop() {
            State& s = GetState();
            for (;;) {
                Request request;
                {
                    std::unique_lock lock(s.mutex);
                    s.wake.wait(lock, [&s] { return !s.queue.empty(); });
                    request = std::move(s.queue.front());
                    s.queue.pop_front();
                }

                Result result;
                result.formID = request.formID;
                result.path = std::move(request.path);
                result.kind = request.kind;
                result.groupStem = std::move(request.groupStem);
                const auto t0 = std::chrono::steady_clock::now();
                if (result.kind == RequestKind::RawFile || result.kind == RequestKind::FontFile)
                    result.ok = ReadFileBytes(result.path, result.bytes);
                else
                    result.ok = DecodeSvgFile(result.path.c_str(), request.targetPx, result.image);
                result.ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();

                std::lock_guard lock(s.mutex);
                s.results.push_back(std::move(result));
            }
        }
    }

    void Submit(Request request) {
        State& s = GetState();
        {
            std::lock_guard lock(s.mutex);
            s.queue.push_back(std::move(request));
            if (!s.started) {
                s.started = true;
                // Detached on purpose: never a static std::jthread, whose join under the DLL loader lock at exit can
                // deadlock. The process ends the thread at exit, like the timer thread in MagicEquip.cpp.
                std::thread(WorkerLoop).detach();
            }
        }
        s.wake.notify_one();
    }

    std::vector<Result> Take(std::size_t max) {
        std::vector<Result> out;
        State& s = GetState();
        std::lock_guard lock(s.mutex);
        if (s.results.empty() || max == 0) return out;

        const std::size_t n = std::min(max, s.results.size());
        out.reserve(n);
        for (std::size_t i = 0; i < n; ++i) out.push_back(std::move(s.results[i]));
        s.results.erase(s.results.begin(), s.results.begin() + static_cast<std::ptrdiff_t>(n));
        return out;
    }
}
