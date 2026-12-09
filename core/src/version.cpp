#include <universalvideodownloader/version.hpp>

#include "version_config.hpp"

std::string_view universalvideodownloader::version() noexcept
{
    return UNIVERSALVIDEODOWNLOADER_PROJECT_VERSION;
}
