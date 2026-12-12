#pragma once
#include "swiv3d/asset_pack.hpp"
#include "swiv3d/raster.hpp"
namespace swiv3d::detail {
std::shared_ptr<const RasterAssets> make_pack_assets(const RasterAssets& base, const AssetPack& pack,
                                                     const std::string& level,
                                                     const std::array<std::uint8_t, palette_bytes>& palette);
}
