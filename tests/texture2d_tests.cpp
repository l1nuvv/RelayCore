#include "relaycore/render/texture2d.h"

#include <cstdint>
#include <doctest/doctest.h>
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
