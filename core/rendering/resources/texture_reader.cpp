#include <core/rendering/resources/texture_reader.h>
#include <core/io/file_reader.h>

namespace hh {

void TextureReader::start()
{
    if (worker.joinable()) return;
    quit = false;
    worker = std::thread([this] { _run(); });
}

void TextureReader::stop()
{
    cancel_all();
    {
        std::lock_guard<std::mutex> lock(mutex);
        quit = true;
    }
    wake.notify_all();
    if (worker.joinable()) worker.join();
}

void TextureReader::submit(Request&& r_request)
{
    {
        std::lock_guard<std::mutex> lock(mutex);
        pending.push_back(std::move(r_request));
    }
    wake.notify_one();
}

void TextureReader::drain(std::vector<Result>& r_out)
{
    std::lock_guard<std::mutex> lock(mutex);
    r_out.insert(r_out.end(), finished.begin(), finished.end());
    finished.clear();
}

void TextureReader::cancel_all()
{
    std::unique_lock<std::mutex> lock(mutex);
    pending.clear();
    idle.wait(lock, [this] { return !busy; });
    finished.clear();
}

void TextureReader::_run()
{
    std::unique_lock<std::mutex> lock(mutex);
    for (;;) {
        wake.wait(lock, [this] { return quit || !pending.empty(); });
        if (quit) return;
        const Request request = std::move(pending.front());
        pending.pop_front();
        busy = true;
        lock.unlock();
        FileReader file;
        const bool ok = file.open(request.path) && file.read(request.offset, request.dst, (size_t)request.size);
        file.close();
        lock.lock();
        busy = false;
        finished.push_back({ request.id, ok });
        idle.notify_all();
    }
}

}
