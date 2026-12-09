#ifndef UNIVERSALVIDEODOWNLOADER_C_H
#define UNIVERSALVIDEODOWNLOADER_C_H

/* Universal Video Downloader C ABI. Strings are UTF-8. Every function returns a status and never throws. */

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#if defined(UNIVERSALVIDEODOWNLOADER_C_BUILD)
#define UNIVERSALVIDEODOWNLOADER_API __declspec(dllexport)
#else
#define UNIVERSALVIDEODOWNLOADER_API __declspec(dllimport)
#endif
#define UNIVERSALVIDEODOWNLOADER_CALL __cdecl
#else
#define UNIVERSALVIDEODOWNLOADER_API __attribute__((visibility("default")))
#define UNIVERSALVIDEODOWNLOADER_CALL
#endif

#ifdef __cplusplus
#define UNIVERSALVIDEODOWNLOADER_NOEXCEPT noexcept
extern "C" {
#else
#define UNIVERSALVIDEODOWNLOADER_NOEXCEPT
#endif

/* Status codes never change meaning. */
typedef int32_t universalvideodownloader_status;
enum {
    UNIVERSALVIDEODOWNLOADER_OK = 0,
    UNIVERSALVIDEODOWNLOADER_INVALID_ARGUMENT = 1,
    UNIVERSALVIDEODOWNLOADER_BUFFER_TOO_SMALL = 2,
    UNIVERSALVIDEODOWNLOADER_INTERNAL_ERROR = 3
};

/* Increases with every incompatible change to this header. */
UNIVERSALVIDEODOWNLOADER_API universalvideodownloader_status UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_get_abi_version(uint32_t* version) UNIVERSALVIDEODOWNLOADER_NOEXCEPT;

/* required receives the byte count including the NUL. Pass NULL and zero to query it. */
UNIVERSALVIDEODOWNLOADER_API universalvideodownloader_status UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_get_version(char* buffer, size_t capacity, size_t* required) UNIVERSALVIDEODOWNLOADER_NOEXCEPT;

/* The UTF-8 message for the most recent failed call on this thread, or an empty string.
   Valid until the next call on this thread. */
UNIVERSALVIDEODOWNLOADER_API const char* UNIVERSALVIDEODOWNLOADER_CALL universalvideodownloader_last_error(void) UNIVERSALVIDEODOWNLOADER_NOEXCEPT;

#ifdef __cplusplus
}
#endif

#endif
