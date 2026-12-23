#pragma once
#include <cstddef>
#include <vector>

// One interface file compiled into the program (see cmake/embed.cmake).
struct Asset {
  const char* path;
  const unsigned char* data;
  std::size_t size;
};

const std::vector<Asset>& embedded_assets();
