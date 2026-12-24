find_package(wxWidgets COMPONENTS core base QUIET)
if(NOT wxWidgets_FOUND)
    message(STATUS "wxWidgets not found: the window frontend (qnes) is not built")
    return()
endif()

include(${wxWidgets_USE_FILE})
add_executable(qnes MACOSX_BUNDLE main.cpp)
set_target_properties(qnes PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "qnes"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.qsrahman.qnes")
target_compile_options(qnes PRIVATE ${QNES_WARNING_FLAGS})
target_link_libraries(qnes PRIVATE qnes_core ${wxWidgets_LIBRARIES})
