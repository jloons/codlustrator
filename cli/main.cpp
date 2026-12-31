#include "common/version.h"
#include "render/session.h"

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc >= 2) {
        std::string_view arg = argv[1];
        if (arg == "--version" || arg == "-v") {
            std::cout << "codelustrator " << codelustrator::version_string() << "\n";
            return 0;
        }
    }

    codelustrator::render::RenderSession session;
    std::cout << "codelustrator " << codelustrator::version_string() << " (renderer: "
              << (session.is_ready() ? "ready" : "unavailable") << ")\n";
    std::cout << "Usage: codelustrator [--version]\n";
    return session.is_ready() ? 0 : 1;
}
