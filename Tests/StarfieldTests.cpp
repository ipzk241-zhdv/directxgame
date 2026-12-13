#include <DX3D/Core/JobSystem.h>
#include <DX3D/Graphics/Environment/Starfield.h>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

int main()
{
    using namespace dx3d::Starfield;
    namespace fs = std::filesystem;
    dx3d::JobSystem::Lifetime pool;
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path() / ("dx3d-sky-" + std::to_string(id));
    if (!fs::create_directory(dir)) return 1;
    const auto path = dir / "test.bin";
    const auto original = loadOrBake(path);
    for (const auto& face : original)
    {
        assert(face.size() == FaceSize * FaceSize);
        const auto bright = std::count_if(face.begin(), face.end(), [](Pixel p) { return p.r > 80; });
        assert(bright > 100 && bright < face.size() / 10);
    }

    const auto bytes = fs::file_size(path);
    auto verify = [&] {
        const auto result = loadOrBake(path);
        assert(fs::file_size(path) == bytes);
        for (unsigned i = 0; i < FaceCount; ++i)
        {
            assert(result[i].size() == original[i].size());
            assert(std::memcmp(original[i].data(), result[i].data(), original[i].size() * sizeof(Pixel)) == 0);
        }
    };
    verify();
    fs::resize_file(path, 12);
    verify();
    std::fstream(path, std::ios::binary | std::ios::in | std::ios::out).put('!');
    verify();
    assert(std::ifstream(path, std::ios::binary).get() != '!');
    fs::remove(path);
    fs::remove(dir);
    std::cout << "All six faces, cache round trip, truncation and header recovery passed.\n";
}
