#include "cli/app.h"

#include <iostream>

int main(int argc, char** argv) {
    return codelustrator::cli::run(argc, argv, std::cout, std::cerr);
}
