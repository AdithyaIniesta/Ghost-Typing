#include <iostream>

#include "Pinhole.h"

int main() {
    const Pinhole camera{800.0, 640.0, 360.0};
    const Pixel pixel = project(camera, 0.5, -0.25, 4.0);

    std::cout << pixel.x << " " << pixel.y << "\n";
    return 0;
}
