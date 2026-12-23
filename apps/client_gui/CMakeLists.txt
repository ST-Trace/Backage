set(BACKAGE_GUI_SOURCES
    Main.cpp
    GuiApplication.cpp
)

if(WIN32)
    list(APPEND BACKAGE_GUI_SOURCES GuiWindow.cpp)
endif()

add_executable(BackageClientGui ${BACKAGE_GUI_SOURCES})
target_link_libraries(BackageClientGui PRIVATE Backage::ClientCore)
backage_apply_build_options(BackageClientGui)

if(WIN32)
    target_compile_definitions(BackageClientGui PRIVATE UNICODE _UNICODE)
    target_link_libraries(BackageClientGui PRIVATE user32 gdi32)
    set_target_properties(BackageClientGui PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
