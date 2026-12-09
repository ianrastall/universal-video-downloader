#include <universalvideodownloader_c.h>

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Line %d: %s (%s)\n", __LINE__, #condition, universalvideodownloader_last_error()); \
        return 1; \
    } \
} while (0)

int main(void)
{
    uint32_t abi_version = 0;
    size_t required = 0;
    char version[64] = "";

    CHECK(universalvideodownloader_get_abi_version(NULL) == UNIVERSALVIDEODOWNLOADER_INVALID_ARGUMENT);
    CHECK(universalvideodownloader_last_error()[0] != '\0');
    CHECK(universalvideodownloader_get_abi_version(&abi_version) == UNIVERSALVIDEODOWNLOADER_OK);
    CHECK(abi_version >= 1 && universalvideodownloader_last_error()[0] == '\0');

    CHECK(universalvideodownloader_get_version(NULL, 0, &required) == UNIVERSALVIDEODOWNLOADER_OK);
    CHECK(required > 1 && required <= sizeof(version));
    CHECK(universalvideodownloader_get_version(version, required - 1, &required) == UNIVERSALVIDEODOWNLOADER_BUFFER_TOO_SMALL);
    CHECK(version[0] == '\0' && universalvideodownloader_last_error()[0] != '\0');
    CHECK(universalvideodownloader_get_version(version, required, &required) == UNIVERSALVIDEODOWNLOADER_OK);
    CHECK(strlen(version) + 1 == required && universalvideodownloader_last_error()[0] == '\0');
    return 0;
}
