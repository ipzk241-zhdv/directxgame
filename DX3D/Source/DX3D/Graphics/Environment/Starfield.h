#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace dx3d::Starfield
{
    constexpr unsigned FaceSize = 2048;
    constexpr unsigned FaceCount = 6;
    constexpr unsigned StarCount = 16000;
    constexpr unsigned Seed = 42;

    struct Pixel { uint8_t r, g, b, a; };
    using Faces = std::array<std::vector<Pixel>, FaceCount>;

    // Produces RGBA8 faces in D3D order: +X, -X, +Y, -Y, +Z, -Z.
    Faces bake();
    Faces loadOrBake(const std::filesystem::path& cache);
}
