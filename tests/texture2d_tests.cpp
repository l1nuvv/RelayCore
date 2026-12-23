#include "relaycore/render/shared_texture_images.h"
#include "relaycore/render/texture2d.h"

#include <cstdint>
#include <doctest/doctest.h>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace RelayCore::render;

TEST_CASE("owned texture pixels retain their allocation when adopted")
{
    const std::vector<std::uint8_t> expected{1, 2, 3, 255, 4, 5, 6, 255};
    CpuRgbaTextureData data{2, 1, expected};
    const auto* pixels = data.pixels.data();

    Texture2D texture;
    texture.initialize_rgba(std::move(data), TextureEncoding::srgb);

    REQUIRE(texture.valid());
    CHECK(texture.cpu_data()->width == 2);
    CHECK(texture.cpu_data()->height == 1);
    CHECK(texture.cpu_data()->pixels.data() == pixels);
    CHECK(texture.cpu_data()->pixels == expected);
    CHECK(texture.encoding() == TextureEncoding::srgb);
}

TEST_CASE("borrowed texture pixels are copied even from the texture being replaced")
{
    Texture2D texture;
    std::vector<std::uint8_t> borrowed{20, 40, 60, 255};
    texture.initialize_rgba(1, 1, borrowed, TextureEncoding::srgb);
    const auto* pixels = texture.cpu_data()->pixels.data();
    CHECK(pixels != borrowed.data());

    borrowed[0] = 90;
    CHECK(texture.cpu_data()->pixels[0] == 20);
    texture.initialize_rgba(1, 1, texture.cpu_data()->pixels, TextureEncoding::linear);
    REQUIRE(texture.valid());
    CHECK(texture.cpu_data()->pixels[0] == 20);
    CHECK(texture.encoding() == TextureEncoding::linear);
}

TEST_CASE("texture validation rejects invalid owned and borrowed replacements")
{
    Texture2D texture;
    texture.initialize_rgba(CpuRgbaTextureData{1, 1, {1, 2, 3, 255}}, TextureEncoding::srgb);
    const auto original = texture.cpu_data();
    CpuRgbaTextureData bad_payload{1, 1, {7, 8, 9}};
    const auto* invalid_pixels = bad_payload.pixels.data();

    CHECK_THROWS_WITH(
        texture.initialize_rgba(0, 1, bad_payload.pixels, TextureEncoding::linear),
        "Texture2D requires positive dimensions"
    );
    CHECK_THROWS_WITH(
        texture.initialize_rgba(CpuRgbaTextureData{0, 1, {}}, TextureEncoding::linear),
        "Texture2D requires positive dimensions"
    );
    CHECK_THROWS_WITH(
        texture.initialize_rgba(1, 1, bad_payload.pixels, TextureEncoding::linear),
        "Texture2D RGBA upload size mismatch"
    );
    CHECK_THROWS_WITH(
        texture.initialize_rgba(std::move(bad_payload), TextureEncoding::linear),
        "Texture2D RGBA upload size mismatch"
    );
    CHECK(bad_payload.pixels.data() == invalid_pixels);
    CHECK(texture.cpu_data().get() == original.get());
    CHECK(texture.encoding() == TextureEncoding::srgb);
}

TEST_CASE("shared GPU texture lookup does not retain CPU pixels or retired images")
{
    struct Image {
        int upload = 0;
    };
    SharedTextureImages<Image> cache;
    Texture2D texture;
    texture.initialize_rgba(CpuRgbaTextureData{1, 1, {1, 2, 3, 255}}, TextureEncoding::linear);
    auto source = texture.resource_lifetime();
    int uploads = 0;
    const auto upload = [&](Image& image, const CpuRgbaTextureData&, TextureEncoding) {
        image.upload = ++uploads;
    };
    auto first = cache.acquire(texture, upload);
    auto second = cache.acquire(texture, upload);
    CHECK(first.get() == second.get());
    CHECK(uploads == 1);

    // Replacing an authored texture does not disturb materials still using its
    // previous image, even when they are awaiting GPU completion.
    texture.initialize_rgba(CpuRgbaTextureData{1, 1, {4, 5, 6, 255}}, TextureEncoding::linear);
    CHECK(source.expired());
    auto replacement = cache.acquire(texture, upload);
    CHECK(replacement.get() != first.get());
    CHECK(replacement->upload == 2);
    first.reset();
    CHECK(second->upload == 1);
    std::weak_ptr<const Image> retired = second;
    second.reset();
    CHECK(retired.expired());
    cache.collect();
    CHECK(cache.acquire(texture, upload).get() == replacement.get());

    replacement.reset();
    cache.collect();
    CHECK_THROWS_AS(
        cache.acquire(
            texture,
            [](auto&, const auto&, auto) {
                throw std::runtime_error("upload failed");
            }
        ),
        std::runtime_error
    );
    CHECK(cache.acquire(texture, upload)->upload == 3);
}
