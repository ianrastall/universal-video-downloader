add_library(viewmodels STATIC
    src/main_view_model.cpp src/jobs.cpp src/integrations.cpp
    include/universalvideodownloader/main_view_model.hpp)
target_include_directories(viewmodels PUBLIC include)
target_link_libraries(viewmodels PUBLIC services Qt6::Core Qt6::Gui)
set_target_properties(viewmodels PROPERTIES AUTOMOC ON)
titania_set_warnings(viewmodels)
