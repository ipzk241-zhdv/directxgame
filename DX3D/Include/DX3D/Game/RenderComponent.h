#pragma once
#include <DX3D/Graphics/Resources/ModelGPU.h>
#include <DX3D/Graphics/Resources/Light.h>

namespace dx3d {
    struct RenderComponent {
        ModelGPU* model = nullptr;

        bool castsShadow = true;
        bool visible = true;
        std::shared_ptr<Material> materialOverride;
        StarLightSettings starLight;
    };
}
