#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace RelayCore::render
{
    enum class TextureEncoding {
        linear,
        srgb,
    };

    struct CpuRgbaTextureData {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> pixels{};
    };

    class Texture2D {
    public:
        Texture2D() = default;

        ~Texture2D() noexcept;

        Texture2D(const Texture2D&) = delete;

        auto operator=(const Texture2D&) -> Texture2D& = delete;

        Texture2D(Texture2D&& other) noexcept;

        auto operator=(Texture2D&& other) noexcept -> Texture2D&;

        void initialize_rgba(int width, int height, std::span<const std::uint8_t> pixels, TextureEncoding encoding);
        void initialize_rgba(CpuRgbaTextureData&& data, TextureEncoding encoding);

        [[nodiscard]] auto cpu_data() const noexcept -> const std::shared_ptr<const CpuRgbaTextureData>&
        {
            return cpu_data_;
        }
        // The renderer tracks a published texture, not the allocation containing its texels.
        [[nodiscard]] auto resource_key() const noexcept -> const void*
        {
            return separate_identity_ ? static_cast<const void*>(separate_identity_.get()) : cpu_data_.get();
        }
        [[nodiscard]] auto resource_lifetime() const noexcept -> std::weak_ptr<const void>
        {
            return separate_identity_ ? std::weak_ptr<const void>{separate_identity_} : cpu_data_;
        }
        [[nodiscard]] auto encoding() const noexcept -> TextureEncoding
        {
            return encoding_;
        }

        [[nodiscard]] auto valid() const noexcept -> bool;

    private:
        friend class StaticModelCache;
        void reset() noexcept;

        std::shared_ptr<const CpuRgbaTextureData> cpu_data_;
        // Needed only when distinct published resources share the same immutable pixel allocation.
        std::shared_ptr<const std::byte> separate_identity_;
        TextureEncoding encoding_ = TextureEncoding::linear;
    };
} // namespace RelayCore::render
