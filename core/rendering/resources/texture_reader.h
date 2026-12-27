#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace hh {

struct TextureReader
{
    struct Request {
        uint32_t id = 0;
        std::filesystem::path path;
        uint64_t offset = 0;
        uint64_t size = 0;
        void* dst = nullptr;
    };

    struct Result {
        uint32_t id = 0;
        bool ok = false;
    };

    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    std::condition_variable idle;
    std::deque<Request> pending;
    std::vector<Result> finished;
    bool busy = false;
    bool quit = false;

    void start();
    void stop();
    void submit(Request&& r_request);
    void drain(std::vector<Result>& r_out);
    void cancel_all();
    void _run();
};

}
