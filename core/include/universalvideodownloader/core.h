#ifndef UVD_CORE_H
#define UVD_CORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum uvd_event_kind {
    UVD_PROGRESS, UVD_TITLE, UVD_FILE, UVD_STREAMS, UVD_DESTINATION, UVD_PLAYLIST, UVD_STAGE, UVD_LOG
};

typedef struct uvd_event {
    int32_t kind;
    const char* text;
    size_t length;
    double downloaded, total, speed, eta; /* NaN means unavailable. */
    int32_t index, count;
    uint8_t error;
} uvd_event;

typedef void (*uvd_event_callback)(void* context, const uvd_event* event);
/* Synchronous. Event and UTF-8 text are borrowed for the duration of the callback.
   Returns 0 on success or a negative status on invalid input or parser failure. */
int32_t uvd_parse_event(const char* text, size_t size, uint8_t stderr_line,
                        uvd_event_callback callback, void* context);

#ifdef __cplusplus
}
#endif
#endif
