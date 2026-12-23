#include "ServerApplication.hpp"

int main(int argc, char** argv) {
    backage::server_app::ServerApplication application;
    return application.Run(argc, argv);
}
