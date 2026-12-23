add_library(backage_protocol STATIC
    BackgeType.cpp
    BackgeTypeNames.cpp
    Message.cpp
)

add_library(Backage::Protocol ALIAS backage_protocol)

target_link_libraries(backage_protocol PUBLIC backage_core)

backage_apply_build_options(backage_protocol)
