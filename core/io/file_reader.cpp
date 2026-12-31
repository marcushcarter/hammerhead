#include <core/io/file_reader.h>
#include <algorithm>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace hh {

static constexpr size_t READ_CHUNK = 8 * 1024 * 1024;

bool FileReader::open(const std::filesystem::path& p_path)
{
    close();
#ifdef _WIN32
    handle = (intptr_t)CreateFileW(p_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
#else
    handle = ::open(p_path.c_str(), O_RDONLY | O_CLOEXEC);
#endif
    return is_open();
}

bool FileReader::read(uint64_t p_offset, void* r_data, size_t p_size)
{
    for (size_t done = 0; done < p_size;) {
        const uint64_t at = p_offset + done;
        const size_t want = std::min(READ_CHUNK, p_size - done);
        uint8_t* dst = static_cast<uint8_t*>(r_data) + done;
#ifdef _WIN32
        OVERLAPPED position{};
        position.Offset = (DWORD)(at & 0xFFFFFFFFull);
        position.OffsetHigh = (DWORD)(at >> 32);
        DWORD got = 0;
        if (!ReadFile((HANDLE)handle, dst, (DWORD)want, &got, &position) || got == 0) return false;
#else
        const ssize_t got = pread((int)handle, dst, want, (off_t)at);
        if (got <= 0) return false;
#endif
        done += (size_t)got;
    }
    return true;
}

void FileReader::close()
{
    if (!is_open()) return;
#ifdef _WIN32
    CloseHandle((HANDLE)handle);
#else
    ::close((int)handle);
#endif
    handle = CLOSED;
}

}
