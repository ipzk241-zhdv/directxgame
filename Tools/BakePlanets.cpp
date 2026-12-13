// Offline authoring tool. Run from the repo root; the game only needs the PNGs.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    namespace fs = std::filesystem;
    constexpr int width = 2048, height = 1024;
    constexpr double pi = std::numbers::pi;
    struct Vec
    {
        double x, y, z;
        Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
        Vec operator*(double k) const { return {x*k, y*k, z*k}; }
    };

    double unit(double t) { return std::clamp(t, 0.0, 1.0); }
    double smooth(double t) { t = unit(t); return t*t*(3-2*t); }
    Vec mix(Vec a, Vec b, double t) { return a*(1-unit(t)) + b*unit(t); }

    // Stateless lattice noise in 3D. Identical directions give identical colors
    // at the wrap boundary and converge to a single color at each pole.
    double hash(int x, int y, int z)
    {
        uint32_t h = x*0x9e3779b1u ^ y*0x85ebca77u ^ z*0xc2b2ae3du;
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return h / 2147483648.0 - 1;
    }

    double noise(Vec p)
    {
        int x = int(std::floor(p.x)), y = int(std::floor(p.y)), z = int(std::floor(p.z));
        double u = smooth(p.x-x), v = smooth(p.y-y), w = smooth(p.z-z);
        auto row = [&](int j, int k) { return std::lerp(hash(x,j,k), hash(x+1,j,k), u); };
        auto plane = [&](int k) { return std::lerp(row(y,k), row(y+1,k), v); };
        return std::lerp(plane(z), plane(z+1), w);
    }

    double terrain(Vec p, int layers, double decay = 0.55)
    {
        double sum = 0, weight = 1;
        for (int i=0; i<layers; ++i)
        {
            sum += weight * noise(p);
            weight *= decay;
            p = Vec{p.y, p.z, p.x}*2.03 + Vec{3,7,5};
        }
        return sum;
    }

    struct Pixel { BYTE b,g,r; };
    using Image = std::vector<Pixel>;
    Pixel rgb(Vec color)
    {
        auto channel = [](double c) { return BYTE(std::clamp(c, 0.0, 255.0)); };
        return {channel(color.z), channel(color.y), channel(color.x)};
    }

    void check(HRESULT result)
    {
        if (FAILED(result)) throw std::runtime_error("WIC encoding failed");
    }

    void save(IWICImagingFactory& factory, const char* name, Image& image)
    {
        const fs::path folder = "DX3D/Assets/Textures";
        fs::create_directories(folder);
        const auto path = folder / name;
        ComPtr<IWICStream> stream;
        check(factory.CreateStream(&stream));
        check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
        ComPtr<IWICBitmapEncoder> encoder;
        check(factory.CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
        ComPtr<IWICBitmapFrameEncode> frame;
        check(encoder->CreateNewFrame(&frame, nullptr));
        check(frame->Initialize(nullptr));
        check(frame->SetSize(width, height));
        GUID format = GUID_WICPixelFormat24bppBGR;
        check(frame->SetPixelFormat(&format));
        if (format != GUID_WICPixelFormat24bppBGR) throw std::runtime_error("Unexpected pixel format");
        check(frame->WritePixels(height, width*3, width*height*3, reinterpret_cast<BYTE*>(image.data())));
        check(frame->Commit());
        check(encoder->Commit());
        std::cout << path << '\n';
    }

    Vec temperate(Vec p, double& roughness)
    {
        const Vec warp{noise(p*4), noise(p*4 + Vec{12,5,3}), noise(p*5)};
        const Vec q = p + warp*0.12 + Vec{3,9,2};
        const double elevation = terrain(q*2.65, 8, 0.59) - 0.10;
        const double latitude = std::abs(p.y);
        const double ice = smooth((latitude + 0.045*terrain(q*9,5) - 0.94)*40);
        const double detail = terrain(q*72, 4);
        const double land = smooth(elevation*90 + 0.5);
        const double arid = smooth(1.4 - 5*std::abs(latitude-0.41) + terrain(q*6,4));
        const double ridge = std::pow(1-unit(std::abs(terrain(q*14,5))), 3) * unit(elevation*1.8);
        Vec sea = mix({10,33,73}, {18,79,124}, elevation+0.92);
        sea = mix(sea, {45,162,173}, smooth((elevation+0.16)*6.25));
        Vec soil = mix({51,100,65}, {198,162,105}, arid);
        soil = mix(soil, {128,112,93}, ridge);
        soil = mix(soil, {229,228,217}, smooth((ridge+latitude*0.35-0.86)*6));
        soil = mix({209,190,142}, soil, smooth(elevation*25));
        soil = soil * (1 + 0.18*detail + 0.11*terrain(q*27,4));
        roughness = std::lerp(0.34, 0.93, std::max(land,ice));
        return mix(mix(sea, soil, land), {220,235,239}, ice);
    }

    Vec desert(Vec p)
    {
        const Vec q = p + Vec{7,2,4};
        const double h = terrain(q*3.3, 7, 0.59);
        const double dunes = terrain(q*45, 5);
        const double ridges = std::abs(terrain(q*8 + Vec{h,h,0}*0.3, 6));
        Vec c = mix({75,42,41}, {194,93,54}, smooth(h+0.67));
        c = mix(c, {235,161,96}, smooth(ridges*0.9+h*0.3));
        c = mix(c, {247,208,163}, smooth((std::abs(p.y)+h*0.05-0.95)*30));
        return c*(1+0.13*dunes + 0.06*std::sin(40*ridges));
    }

    Vec giant(Vec p)
    {
        // Shear the bands into eddies, then curl them around an oval storm.
        const double x = p.x - 0.32, y = (p.y+0.22)*1.7;
        const double r2 = x*x + y*y;
        const double storm = std::exp(-r2*27)*smooth(p.z*3);
        const double angle = storm*5;
        Vec q = p;
        q.y += (x*std::sin(angle) + y*(std::cos(angle)-1))/1.7;
        const double flow = terrain(q*5, 6) * (0.009 + 0.006*std::sin(24*q.y));
        const double belt = q.y + flow;
        const double band = terrain({p.x*0.7, belt*16, p.z*0.7}, 6);
        const double wisps = terrain({p.x*9,belt*120,p.z*9}, 4);
        Vec c = mix({115,65,47}, {224,174,120}, smooth(band+0.6));
        c = mix(c, {247,228,197}, smooth(0.45+0.5*std::cos(27*belt)+0.38*band));
        c = mix(c, {180,75,39}, smooth((storm-0.55)*3));
        return c*(1+0.09*wisps+0.04*terrain(q*50,3));
    }

    // Unit radius keeps the rendered radius equal to the prefab's uniform scale.
    void bakeMesh()
    {
        constexpr int slices = 96, stacks = 48, stride = slices+1;
        std::ofstream out("DX3D/Assets/Models/planet.obj");
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << "# Generated by Tools/BakePlanets.cpp\nmtllib Basic.mtl\nusemtl white\n";
        out << std::fixed << std::setprecision(7);
        for (int j=0; j<=stacks; ++j)
        {
            const double v = double(j)/stacks, latitude = pi*(0.5-v);
            for (int i=0; i<=slices; ++i)
            {
                const double u = double(i)/slices, longitude = 2*pi*(u-0.5);
                const Vec n{std::cos(latitude)*std::sin(longitude), std::sin(latitude),
                            std::cos(latitude)*std::cos(longitude)};
                for (auto prefix : {"v ", "vn "})
                    out << prefix << n.x << ' ' << n.y << ' ' << n.z << '\n';
                // ModelImporter flips both axes. Duplicate the seam with distinct UVs.
                out << "vt " << 1-u << ' ' << 1-v << '\n';
            }
        }
        auto corner = [&](int index) { out << ' ' << index << '/' << index << '/' << index; };
        for (int j=0; j<stacks; ++j)
            for (int i=0; i<slices; ++i)
            {
                const int a = 1+j*stride+i;
                out << "f";
                corner(a);
                if (j != stacks-1) corner(a+stride);
                corner(a+stride+1);
                if (j != 0) corner(a+1);
                out << '\n';
            }
        out.close();
    }

    void bake()
    {
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
        Image verdant(width*height), mask(width*height), rust(width*height), amber(width*height);
        for (int y=0; y<height; ++y)
        {
            const double latitude = pi*(0.5-(y+0.5)/height);
            for (int x=0; x<width; ++x)
            {
                const double longitude = 2*pi*((x+0.5)/width-0.5);
                const Vec p{std::cos(latitude)*std::sin(longitude), std::sin(latitude),
                            std::cos(latitude)*std::cos(longitude)};
                const int i = y*width+x;
                double roughness;
                verdant[i] = rgb(temperate(p, roughness));
                mask[i] = rgb(Vec{255,255,255}*roughness);
                rust[i] = rgb(desert(p));
                amber[i] = rgb(giant(p));
            }
        }
        save(*factory.Get(), "Verdant.png", verdant);
        save(*factory.Get(), "Verdant-roughness.png", mask);
        save(*factory.Get(), "Cinder.png", rust);
        save(*factory.Get(), "Amber.png", amber);
    }
}

int main()
{
    check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    bakeMesh();
    bake();
    CoUninitialize();
}
