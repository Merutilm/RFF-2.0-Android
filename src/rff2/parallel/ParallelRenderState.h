//
// Created by Merutilm on 2025-05-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Fix: deadlock between createThread() and a new thread that had not started yet.
//   Upstream fixed it the same way in c363e42; the code is now identical to upstream, only the comments differ.
//

#pragma once
#include <functional>
#include <future>
#include <mutex>
#include <thread>

#include "vulkan-helper/base/logger.hpp"

namespace merutilm::rff2 {
    class ParallelRenderState final {
        std::mutex mutex;
        std::jthread thread = std::jthread([](const std::stop_token&) {
            //default empty thread
        });


    public:
        ParallelRenderState() = default;

        template<typename T> requires std::is_invocable_r_v<void, T>
        void createThread(T &&func) {
            std::scoped_lock lock(mutex);

            cancelUnsafe();
            // The new thread must not run f() before `thread` holds it: f() reads the stop token through
            // interruptRequested(), i.e. from `thread`. Read too early, it is either the previous (already stopped)
            // thread's token, so f() quits at once, or a data race with the move-assignment below.
            //
            // The original waited for that by locking `mutex` at the start of the new thread. That deadlocks:
            //   main : createThread #1 locks mutex, starts T1, unlocks   (T1 not scheduled yet)
            //   main : createThread #2 locks mutex, cancelUnsafe() -> T1.join()   (waits for T1)
            //   T1   : starts, locks mutex -> blocked, main holds it      (waits for main)
            // Pinch zoom calls createThread many times per second, so on Android this happened regularly.
            //
            // Now the new thread waits for a one-shot signal instead. It is set right after the assignment, still
            // inside this function, so it is always set before any later createThread() can join this thread, and
            // the joined thread never waits for anything the joining thread holds.
            // (A local promise is enough: the new thread only holds the shared_future, whose shared state outlives
            // the promise, and set_value() is called before this function returns.)
            std::promise<void> promise;
            std::shared_future<void> ready = promise.get_future().share();
            thread = std::jthread([ready, f = std::forward<T>(func)]() mutable {
                ready.wait();
                f();
            });
            promise.set_value();
        }

        [[nodiscard]] std::stop_token stopToken() const;

        [[nodiscard]] bool interruptRequested() const;

        void cancel();

        void interrupt();

    private:
        void cancelUnsafe();
    };


}