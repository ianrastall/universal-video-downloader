titania_add_app(app
    OUTPUT_NAME UniversalVideoDownloader
    DISPLAY_NAME "Universal Video Downloader"
    ICON resources/app.ico
    SOURCES main.cpp main_window.cpp main_window.hpp settings.cpp
)
target_link_libraries(app PRIVATE viewmodels titania::ui_docking)
qt_add_resources(app art PREFIX "/art" BASE resources FILES resources/app.ico)
