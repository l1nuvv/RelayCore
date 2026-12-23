#pragma once

#include "relaycore/render/texture2d.h"

#include <array>
#include <map>
#include <memory>
#include <utility>

namespace RelayCore::render
{
    // GPU image identity is immutable pixel ownership plus encoding, not the
    // independently published material/resource identity. Only materials (including
    // GPU-pending retirements) own the images; neither CPU pixels nor images are
    // kept alive by this lookup.
    template<typename Image>
    class SharedTextureImages {
    public:
        template<typename Create>
        auto acquire(const Texture2D& source, Create&& create) -> std::shared_ptr<const Image>
        {
            auto& entry = images_[source.cpu_data()][source.encoding() == TextureEncoding::srgb ? 1 : 0];
            if (auto existing = entry.lock())
                return existing;
            // Allocate the owner before starting an upload, so publishing a
            // submitted image cannot fail due to a shared_ptr allocation.
            auto image = std::make_shared<Image>();
            std::forward<Create>(create)(*image, *source.cpu_data(), source.encoding());
            entry = image;
            return image;
        }

        void collect()
        {
            std::erase_if(images_, [](const auto& pair) {
                return pair.second[0].expired() && pair.second[1].expired();
            });
        }

    private:
        using WeakPixels = std::weak_ptr<const CpuRgbaTextureData>;
        std::map<WeakPixels, std::array<std::weak_ptr<const Image>, 2>, std::owner_less<>> images_;
    };
}
