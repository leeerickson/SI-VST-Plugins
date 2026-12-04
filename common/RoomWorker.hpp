// Room EQ - runs sweep analysis off the audio thread.
//   The audio thread only records; when a recording is complete the engine flags it,
//   and this thread does the FFTs (about half a second of work).
#pragma once
#include "RoomEqDSP.hpp"
#include <thread>
#include <atomic>
#include <chrono>

class RoomWorker {
public:
    explicit RoomWorker(afx::RoomEqEngine* e) : engine(e), thread([this] { loop(); }) {}
    ~RoomWorker() { quit = true; if (thread.joinable()) thread.join(); }

private:
    afx::RoomEqEngine* engine;
    std::atomic<bool> quit { false };
    std::thread thread;
    void loop() {
        while (!quit) {
            if (engine->analysisPending()) engine->analyse();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
};
