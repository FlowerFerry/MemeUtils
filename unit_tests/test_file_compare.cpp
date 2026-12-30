#include <mmutils/fs/file_compare_src.h>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>

namespace {

namespace fs = std::filesystem;
constexpr size_t MiB = 1024 * 1024;

struct file_pair
{
    const fs::path dir = fs::temp_directory_path() /
        ("mmu-compare-" + std::to_string(std::random_device{}()));
    const std::string left = (dir / "a.bin").u8string();
    const std::string right = (dir / fs::u8path(u8"文件 b.bin")).u8string();

    file_pair() { REQUIRE(fs::create_directory(dir)); }
    ~file_pair()
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    static void write(const std::string& path, const std::string& data)
    {
        std::ofstream file(fs::u8path(path), std::ios::binary);
        file.write(data.data(), static_cast<std::streamsize>(data.size()));
        file.close();
        REQUIRE(file.good());
    }

    int compare() const
    {
        return mmu_file_compare(left.c_str(), -1, right.c_str(), -1);
    }
};

} // namespace

TEST_CASE_METHOD(file_pair, "file comparison distinguishes missing, empty and unequal files", "[file_compare]")
{
    write(left, "");
    CHECK(compare() == -1);
    CHECK(mmu_file_compare(right.c_str(), -1, left.c_str(), -1) == -1);
    write(right, "");
    CHECK(compare() == 1);
    write(left, std::string(1, '\0'));
    CHECK(compare() == 0);
}

TEST_CASE_METHOD(file_pair, "file comparison honors explicit UTF-8 path lengths", "[file_compare]")
{
    write(left, "abc");
    write(right, "abc");
    const auto a = left + ".suffix";
    const auto b = right + ".suffix";
    CHECK(mmu_file_compare(a.data(), left.size(), b.data(), right.size()) == 1);
    CHECK(mmu_file_compare(a.data(), -1, b.data(), right.size()) == -1);
}

TEST_CASE_METHOD(file_pair, "file comparison checks every block including a partial tail", "[file_compare]")
{
    // Exercise both sides of the buffered and mapped block boundaries.
    const size_t sizes[] = {511, 512, 513, 1025, MiB, MiB + 1, 2 * MiB, 2 * MiB + 17};
    for (size_t size : sizes) {
        CAPTURE(size);
        std::string data(size, '\0');
        data[size / 2] = '\xff';
        write(left, data);
        write(right, data);
        CHECK(compare() == 1);

        for (size_t pos : {size_t{0}, size / 2, size - 1}) {
            CAPTURE(pos);
            data[pos] ^= 1;
            write(right, data);
            CHECK(compare() == 0);
            data[pos] ^= 1;
        }
    }
}

TEST_CASE_METHOD(file_pair, "mapped comparison handles empty and different sizes without consuming streams",
                 "[file_compare][mmap]")
{
    std::string a, b;
    int expected = 1;
    SECTION("empty files") {}
    SECTION("different lengths") { a = "xyz"; expected = 0; }
    SECTION("same content") { a = b = "xyz"; }
    SECTION("different content") { a = "xyz"; b = "ayz"; expected = 0; }
    write(left, a);
    write(right, b);
    using stream = std::unique_ptr<FILE, decltype(&fclose)>;
    stream first(mgu_fopen(left.c_str(), -1, "rb", -1), fclose);
    stream second(mgu_fopen(right.c_str(), -1, "rb", -1), fclose);
    REQUIRE(first);
    REQUIRE(second);
    REQUIRE(fseek(first.get(), 0, SEEK_END) == 0);
    CHECK(mmu_file_compare_by_mmap(first.get(), second.get()) == expected);
    CHECK(ftell(first.get()) == static_cast<long>(a.size()));
    CHECK(ftell(second.get()) == 0);
}

TEST_CASE_METHOD(file_pair, "mapped comparison preserves both stream offsets and releases multi-window mappings",
                 "[file_compare][mmap]")
{
    std::string bytes(2 * MiB + 17, '\0');
    bytes[MiB] = 'x';
    write(left, bytes);
    int expected = 1;
    SECTION("equal windows") {}
    SECTION("mismatch in the last window visited") {
        bytes.front() = 'y';
        expected = 0;
    }
    write(right, bytes);
    {
        using stream = std::unique_ptr<FILE, decltype(&fclose)>;
        stream first(mgu_fopen(left.c_str(), -1, "rb", -1), fclose);
        stream second(mgu_fopen(right.c_str(), -1, "rb", -1), fclose);
        REQUIRE(first);
        REQUIRE(second);
        REQUIRE(fseek(first.get(), 13, SEEK_SET) == 0);
        REQUIRE(fseek(second.get(), 27, SEEK_SET) == 0);
        CHECK(mmu_file_compare_by_mmap(first.get(), second.get()) == expected);
        CHECK(ftell(first.get()) == 13);
        CHECK(ftell(second.get()) == 27);
    }

    // Windows refuses to shrink a file while an outstanding mapping protects it.
    std::error_code ec;
    fs::resize_file(fs::u8path(left), 0, ec);
    CHECK_FALSE(ec);
    fs::resize_file(fs::u8path(right), 0, ec);
    CHECK_FALSE(ec);
}
