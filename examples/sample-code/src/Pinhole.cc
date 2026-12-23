#include "Pinhole.h"

#include <stdexcept>

Pixel project(const Pinhole& camera, double x, double y, double depth) {
    if (depth <= 0.0) {
        throw std::invalid_argument("The point is behind the camera");
    }

    Pixel pixel;
    pixel.x = camera.focal_length * x / depth + camera.center_x;
    pixel.y = camera.focal_length * y / depth + camera.center_y;
    return pixel;
}
