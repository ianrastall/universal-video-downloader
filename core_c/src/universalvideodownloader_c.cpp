#include <universalvideodownloader_c.h>

#include <universalvideodownloader/version.hpp>

#include <cstring>

namespace {

constexpr uint32_t abiVersion = 1;
thread_local const char* lastError = "";

universalvideodownloader_status fail(universalvideodownloader_status status, const char* message) noexcept
{
    lastError = message;
    return status;
}

}

universalvideodownloader_status UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_get_abi_version(uint32_t* version) noexcept
{
    lastError = "";
    if (!version) {
        return fail(UNIVERSALVIDEODOWNLOADER_INVALID_ARGUMENT, "An ABI version output is required.");
    }
    *version = abiVersion;
    return UNIVERSALVIDEODOWNLOADER_OK;
}

universalvideodownloader_status UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_get_version(char* buffer, size_t capacity, size_t* required) noexcept
{
    lastError = "";
    if (!required || (!buffer && capacity != 0)) {
        return fail(UNIVERSALVIDEODOWNLOADER_INVALID_ARGUMENT, "Provide a size output and a valid buffer or zero capacity.");
    }

    const auto version = universalvideodownloader::version();
    *required = version.size() + 1;
    if (!buffer) {
        return UNIVERSALVIDEODOWNLOADER_OK;
    }
    if (capacity < *required) {
        return fail(UNIVERSALVIDEODOWNLOADER_BUFFER_TOO_SMALL, "The version buffer is too small.");
    }

    std::memcpy(buffer, version.data(), version.size());
    buffer[version.size()] = '\0';
    return UNIVERSALVIDEODOWNLOADER_OK;
}

const char* UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_last_error(void) noexcept
{
    return lastError;
}
