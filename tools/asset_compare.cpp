#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    auto same_bytes(const fs::path& from, const fs::path& to, std::vector<char>& a, std::vector<char>& b) -> bool
    {
        std::error_code error;
        auto remaining = fs::file_size(from, error);
        if (error || fs::file_size(to, error) != remaining || error)
            return false;
        std::ifstream source(from, std::ios::binary), destination(to, std::ios::binary);
        if (!source || !destination)
            return false;
        while (remaining)
        {
            const auto count = std::min<std::uintmax_t>(remaining, a.size());
            source.read(a.data(), static_cast<std::streamsize>(count));
            destination.read(b.data(), static_cast<std::streamsize>(count));
            if (!source || !destination || std::memcmp(a.data(), b.data(), count) != 0)
                return false;
            remaining -= count;
        }
        return source.peek() == std::char_traits<char>::eof() && destination.peek() == std::char_traits<char>::eof()
               && !source.bad() && !destination.bad();
    }
} // namespace

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    if (argc < 5)
        return 1;
    try
    {
        const fs::path authored(argv[1]), generated(argv[2]), destination(argv[3]);
        struct Paths {
            fs::path source, destination;
        };
        std::vector<Paths> files;
        files.reserve(static_cast<std::size_t>(argc - 4));
        for (int i = 4; i < argc; ++i)
        {
            const auto kind = argv[i][0];
            if (kind != 'A' && kind != 'G')
                return 1;
            const fs::path file(argv[i] + 1);
            if (file.empty() || file.has_root_path() || std::ranges::find(file, fs::path{".."}) != file.end())
                return 1;
            files.push_back({(kind == 'G' ? generated : authored) / file, destination / file});
        }
        std::vector<unsigned char> changed(files.size());
        std::array<bool, 2> failed{};
        const auto compare = [&](std::size_t lane) {
            try
            {
                constexpr std::size_t buffer_size = 256 * 1024;
                std::vector<char> a(buffer_size), b(buffer_size);
                for (auto i = lane; i < files.size(); i += failed.size())
                {
                    changed[i] = !same_bytes(files[i].source, files[i].destination, a, b);
                }
            } catch (...)
            {
                failed[lane] = true;
            }
        };
        std::jthread worker(compare, 1);
        compare(0);
        worker.join();
        if (failed[0] || failed[1])
            return 1;
        std::cout << files.size();
        for (std::size_t i = 0; i < changed.size(); ++i)
            if (changed[i])
                std::cout << ';' << i;
    } catch (const std::exception&)
    {
        return 1;
    }
    return std::cout ? 0 : 1;
}
