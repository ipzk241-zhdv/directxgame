#include <DX3D/Graphics/Environment/Starfield.h>
#include <DX3D/Core/JobSystem.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace dx3d::Starfield
{
    namespace
    {
        struct Direction { float x, y, z; };
        struct Star
        {
            Direction direction;
            Pixel color;
            float sigma;
        };

        std::vector<Star> generateStars()
        {
            std::mt19937 random(Seed);
            auto unit = [&] { return static_cast<float>(random() >> 8) / 16777216.0f; };
            std::vector<Star> stars;
            stars.reserve(StarCount);
            for (unsigned i = 0; i < StarCount; ++i)
            {
                // Uniform height, not uniform latitude: avoid bunching at the poles.
                const float y = 2 * unit() - 1;
                const float angle = 2 * std::numbers::pi_v<float> * unit();
                const float radius = std::sqrt(1 - y * y);
                const Direction dir{ radius * std::cos(angle), y, radius * std::sin(angle) };

                // Mostly faint, cool pinpoints with a few brighter, warmer stars.
                const float t = unit();
                const float strength = t * t * t * t * t;
                const float light = 34 + 220 * strength;
                const float warmth = unit();
                const Pixel color{
                    static_cast<uint8_t>(light * (0.75f + 0.25f * warmth)),
                    static_cast<uint8_t>(light * 0.89f),
                    static_cast<uint8_t>(light * (1 - 0.24f * warmth * warmth)), 255 };
                stars.push_back({dir, color, 0.52f + 0.42f * strength});
            }
            return stars;
        }

        // Face-local right, down and forward components. Matches TextureCube.Sample.
        Direction faceSpace(unsigned face, Direction d)
        {
            switch (face)
            {
            case 0: return {-d.z, -d.y,  d.x};
            case 1: return { d.z, -d.y, -d.x};
            case 2: return { d.x,  d.z,  d.y};
            case 3: return { d.x, -d.z, -d.y};
            case 4: return { d.x, -d.y,  d.z};
            default:return {-d.x, -d.y, -d.z};
            }
        }

        void drawStar(std::vector<Pixel>& pixels, unsigned face, const Star& star)
        {
            const auto d = faceSpace(face, star.direction);
            if (d.z < 0.5f) return;

            constexpr int last = FaceSize - 1;
            constexpr float half = FaceSize * 0.5f;
            const float cx = half * (1 + d.x / d.z) - 0.5f;
            const float cy = half * (1 + d.y / d.z) - 0.5f;

            // A star may touch two or three faces. Bound the footprint conservatively,
            // then measure angular distance so its shape agrees across every seam.
            const int reach = static_cast<int>(std::ceil(3 * star.sigma / (d.z * d.z)));
            const int x0 = std::max(0, static_cast<int>(cx) - reach);
            const int x1 = std::min(last, static_cast<int>(cx) + reach);
            const int y0 = std::max(0, static_cast<int>(cy) - reach);
            const int y1 = std::min(last, static_cast<int>(cy) + reach);
            const float scale = half / star.sigma;
            for (int y = y0; y <= y1; ++y)
            {
                for (int x = x0; x <= x1; ++x)
                {
                    const float u = (x + 0.5f) / half - 1;
                    const float v = (y + 0.5f) / half - 1;
                    const float invLength = 1 / std::sqrt(1 + u*u + v*v);
                    const float dx = u * invLength - d.x;
                    const float dy = v * invLength - d.y;
                    const float dz = invLength - d.z;
                    const float distance2 = (dx*dx + dy*dy + dz*dz) * scale * scale;
                    if (distance2 > 9) continue;

                    const float weight = std::exp(-0.5f * distance2);
                    auto& pixel = pixels[y * FaceSize + x];
                    auto blend = [weight](uint8_t& value, uint8_t channel) {
                        value = static_cast<uint8_t>(std::min(255.0f, value + weight * channel));
                    };
                    blend(pixel.r, star.color.r);
                    blend(pixel.g, star.color.g);
                    blend(pixel.b, star.color.b);
                }
            }
        }
    }

    Faces bake()
    {
        const auto stars = generateStars();
        Faces faces;
        JobSystem::Dispatch(FaceCount, 1, [&](JobDispatchArgs args) {
            auto& pixels = faces[args.jobIndex];
            pixels.assign(FaceSize * FaceSize, Pixel{3, 6, 17, 255});
            for (const auto& star : stars)
                drawStar(pixels, args.jobIndex, star);
        });
        JobSystem::Wait();
        return faces;
    }
}
