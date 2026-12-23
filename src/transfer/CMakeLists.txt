if(NOT TARGET Backage::BLAKE3)
    message(FATAL_ERROR
        "Backage::BLAKE3 is missing. Ensure thirdparty/CMakeLists.txt "
        "contains the BLAKE3 section and BACKAGE_WITH_BLAKE3 is ON."
    )
endif()

add_library(backage_transfer STATIC
    FileTransfer.cpp
    DirectoryTransfer.cpp
)

add_library(Backage::Transfer ALIAS backage_transfer)

target_link_libraries(backage_transfer PUBLIC
    backage_core
    backage_protocol
    Backage::Net
    Backage::Glaze
    Backage::BLAKE3
)

backage_apply_build_options(backage_transfer)
