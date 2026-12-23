add_executable(BackageClientTui
    Main.cpp
    TuiApplication.cpp
    TuiViews.cpp
    TuiHelpers.cpp
)

target_link_libraries(BackageClientTui PRIVATE
    Backage::ClientCore
    Backage::Transfer
    Backage::FTXUI
)
backage_apply_build_options(BackageClientTui)
