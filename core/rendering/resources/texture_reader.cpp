#include <core/rendering/resources/texture_reader.h>
#include <windows.h>
#include <algorithm>

namespace hh {

static constexpr uint64_t READ_CHUNK = 8ull * 1024 * 1024;

static bool _read_file(const TextureReader::Request& p_request)
{
    HANDLE file = CreateFileW(p_request.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    for (uint64_t done = 0; ok && done < p_request.size;) {
        const uint64_t at = p_request.offset + done;
        const DWORD bytes = (DWORD)std::min(READ_CHUNK, p_request.size - done);
        OVERLAPPED ov{};
        ov.Offset = (DWORD)(at & 0xFFFFFFFFull);
        ov.OffsetHigh = (DWORD)(at >> 32);
        DWORD read = 0;
        ok = ReadFile(file, (uint8_t*)p_request.dst + done, bytes, &read, &ov) && read == bytes;
        done += bytes;
    }
    CloseHandle(file);
    return ok;
}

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
        const bool ok = _read_file(request);
        lock.lock();
        busy = false;
        finished.push_back({ request.id, ok });
        idle.notify_all();
    }
}

}
