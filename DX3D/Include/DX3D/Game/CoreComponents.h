#pragma once
#include <string>
#include <vector>
#include <memory>
#include <DX3D/Game/Entity.h>
#include <DX3D/Graphics/Resources/ModelGPU.h>

namespace dx3d {

    struct NameComponent {
        std::string name;
    };

    struct TagComponent {
        std::string tag;
    };

    struct ModelComponent {
        std::string modelName;
        std::shared_ptr<ModelGPU> model;
    };

    // Physical data shared by the current patched-conic model and a future
    // numerical N-body solver. Transform remains the render/editor state.
    struct CelestialBodyComponent {
        double mass = 1.0;
        double radius = 1.0;
        bool providesGravity = true;
        bool systemRoot = false;
    };


}
