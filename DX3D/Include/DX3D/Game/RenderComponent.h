#pragma once
#include <DX3D/Graphics/Resources/ModelGPU.h>

namespace dx3d {
    struct RenderComponent {
        ModelGPU* model = nullptr;

        bool castsShadow = true;
        bool visible = true;
    };
}
