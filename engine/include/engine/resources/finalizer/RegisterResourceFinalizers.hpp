#pragma once

namespace engine::asset {
class FinalizerRegistry;
}

namespace engine::resources {
void RegisterResourceFinalizers(asset::FinalizerRegistry &registry);
}
