#pragma once

#include "engine/assets/core/Asset.hpp"
#include "engine/assets/core/AssetHandle.hpp"
#include "engine/assets/core/AssetType.hpp"
#include "engine/assets/core/ImportedAssetData.hpp"

#include <functional>
#include <memory>
#include <unordered_map>

namespace engine::asset {

class FinalizerRegistry {
public:
  using FinalizeFn = std::function<std::shared_ptr<Asset>(
      AssetHandle, const ImportedAssetData &)>;

  template <typename T>
  void
  Register(AssetType type,
           std::function<std::shared_ptr<Asset>(AssetHandle, const T &)> fn) {
    m_fns[type] = [fn = std::move(fn)](AssetHandle h,
                                       const ImportedAssetData &data) {
      return fn(h, static_cast<const T &>(data));
    };
  }

  std::shared_ptr<Asset> Finalize(AssetHandle handle,
                                  const ImportedAssetData &data) const {
    auto it = m_fns.find(data.GetAssetType());
    return it == m_fns.end() ? nullptr : it->second(handle, data);
  }

  bool Has(AssetType type) const { return m_fns.count(type) != 0; }

private:
  std::unordered_map<AssetType, FinalizeFn> m_fns;
};

} // namespace engine::asset
