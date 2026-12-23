#pragma once

// A camera without lens distortion.
struct Pinhole {
    double focal_length;
    double center_x;
    double center_y;
};

struct Pixel {
    double x;
    double y;
};

// Projects a point in front of the camera into the image.
Pixel project(const Pinhole& camera, double x, double y, double depth);
