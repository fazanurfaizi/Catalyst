#pragma once

namespace engine::graphics {
class Device;
}

namespace engine::asset {
class FinalizerRegistry;
}

namespace engine::resources {
void RegisterResourceFinalizers(asset::FinalizerRegistry &registry,
                                graphics::Device &device);
}
