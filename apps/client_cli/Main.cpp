#include "ClientCliApplication.hpp"

int main(int argc, char** argv) {
    backage::cli::ClientCliApplication application;
    return application.Run(argc, argv);
}
