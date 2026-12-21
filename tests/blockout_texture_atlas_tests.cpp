#include "relaycore/core/log.h"
#include "relaycore/core/paths.h"
#include "relaycore/core/profiling.h"
#include "relaycore/render/blockout_texture_atlas.h"

#include <SDL3/SDL_surface.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <doctest/doctest.h>
#include <filesystem>
#include <memory>

#include "scoped_temp_directory.h"
#include "scoped_test_logger.h"

TEST_CASE("blockout texture atlas loads from external asset")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const auto atlas =
        RelayCore::render::load_blockout_texture_atlas(RelayCore::core::asset_path("textures/blockout_atlas.bmp"));

    REQUIRE(atlas.has_value());
    CHECK(atlas->width == 2048);
    CHECK(atlas->height == 1024);
    CHECK(atlas->pixels.size() == static_cast<std::size_t>(atlas->width * atlas->height * 4));

    RelayCore::log::shutdown();
}

TEST_CASE("blockout texture atlas is generated with expected dimensions and alpha")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};

    const RelayCore::render::CpuRgbaTextureData atlas = RelayCore::render::build_blockout_texture_atlas();

    CHECK((atlas.width % 8) == 0);
    CHECK((atlas.height % 4) == 0);
    REQUIRE(atlas.pixels.size() == static_cast<std::size_t>(atlas.width * atlas.height * 4));

    REQUIRE_FALSE(atlas.pixels.empty());
    CHECK(atlas.pixels[3] == 255);
    CHECK(atlas.pixels[(atlas.width * 4) - 1] == 255);
    const auto tile_row_bytes = static_cast<std::size_t>(atlas.width / 8) * 4;
    bool distinct_tiles = false;
    for (int row = 0; row < atlas.height / 4; ++row)
    {
        const auto first = atlas.pixels.begin() + static_cast<std::ptrdiff_t>(row * atlas.width * 4);
        distinct_tiles |= !std::equal(first, first + tile_row_bytes, first + tile_row_bytes);
    }
    CHECK(distinct_tiles);

    RelayCore::log::shutdown();
}

TEST_CASE("blockout atlas preserves rows and alpha for packed and indexed BMPs")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

    for (const SDL_PixelFormat format : {SDL_PIXELFORMAT_ARGB8888, SDL_PIXELFORMAT_INDEX8})
    {
        const auto path = temp.path() / "fixture.bmp";
        Surface source{SDL_CreateSurface(24, 12, format), SDL_DestroySurface};
        REQUIRE(source != nullptr);
        auto* bytes = static_cast<std::uint8_t*>(source->pixels);
        if (format == SDL_PIXELFORMAT_INDEX8)
        {
            auto* palette = SDL_CreateSurfacePalette(source.get());
            REQUIRE(palette != nullptr);
            const SDL_Color colors[]{{13, 167, 251, 255}, {240, 16, 45, 255}, {100, 110, 30, 255}};
            REQUIRE(SDL_SetPaletteColors(palette, colors, 0, 3));
            for (int y = 0; y < source->h; ++y)
                for (int x = 0; x < source->w; ++x)
                    bytes[y * source->pitch + x] = static_cast<std::uint8_t>((x + 2 * y) % 3);
        } else
        {
            const auto* details = SDL_GetPixelFormatDetails(format);
            REQUIRE(details != nullptr);
            for (int y = 0; y < source->h; ++y)
                for (int x = 0; x < source->w; ++x)
                {
                    const auto pixel = SDL_MapRGBA(
                        details,
                        nullptr,
                        static_cast<std::uint8_t>(x * 7),
                        static_cast<std::uint8_t>(y * 17),
                        static_cast<std::uint8_t>(x + y),
                        static_cast<std::uint8_t>(70 + x + y)
                    );
                    std::memcpy(bytes + y * source->pitch + x * 4, &pixel, sizeof(pixel));
                }
        }
        REQUIRE(SDL_SaveBMP(source.get(), path.string().c_str()));

        // The general SDL surface conversion is the reference for each row.
        Surface loaded{SDL_LoadBMP(path.string().c_str()), SDL_DestroySurface};
        REQUIRE(loaded != nullptr);
        Surface expected{SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface};
        REQUIRE(expected != nullptr);
        const auto atlas = RelayCore::render::load_blockout_texture_atlas(path);
        REQUIRE(atlas.has_value());
        REQUIRE(atlas->width == expected->w);
        REQUIRE(atlas->height == expected->h);
        const auto pitch = static_cast<std::size_t>(expected->w) * 4;
        const auto* expected_bytes = static_cast<const std::uint8_t*>(expected->pixels);
        REQUIRE(atlas->pixels.size() == pitch * static_cast<std::size_t>(expected->h));
        for (int y = 0; y < expected->h; ++y)
        {
            const auto row = static_cast<std::size_t>(y);
            CHECK(std::memcmp(atlas->pixels.data() + row * pitch, expected_bytes + y * expected->pitch, pitch) == 0);
        }
    }
}

TEST_CASE("blockout atlas rejects incompatible tile grids")
{
    RelayCore::test::ScopedTempDirectory temp;
    RelayCore::test::ScopedTestLogger logger{temp.path() / "logs"};
    const auto path = temp.path() / "seven_by_four.bmp";
    const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{
        SDL_CreateSurface(7, 4, SDL_PIXELFORMAT_ARGB8888),
        SDL_DestroySurface
    };
    REQUIRE(surface != nullptr);
    REQUIRE(SDL_SaveBMP(surface.get(), path.string().c_str()));
    CHECK_FALSE(RelayCore::render::load_blockout_texture_atlas(path).has_value());
}
