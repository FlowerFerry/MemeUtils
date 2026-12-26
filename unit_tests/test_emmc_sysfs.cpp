#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>      // Windows: unit_tests/test_support/win_dirent shim

#include <meme/string.h>
#include <mego/predef/os/linux.h>
#include <mego/predef/os/windows.h>
#include <mego/predef/symbol/inline.h>
#include <mego/util/math.h>

//-----------------------------------------------------------------------------
// Exercise emmc.h's Linux sysfs branch on every host: force the OS switch on
// (the dependencies above are already included under their real configuration)
// and replace directory and file access with a fake sysfs.
//-----------------------------------------------------------------------------
#undef MEGO_OS__LINUX__AVAILABLE
#define MEGO_OS__LINUX__AVAILABLE (1)

// Keep these functions TU-local (plain static instead of always_inline) so the
// mock does not need to collocate with other TUs' copies of emmc.h.
#undef MG_CAPI_INLINE
#define MG_CAPI_INLINE static

#ifndef PATH_MAX
#define PATH_MAX 260
#endif

namespace {

struct sysfs_mock
{
    std::vector<std::string> opened;
    int null_returns = 0;
    std::vector<dirent> entries;
    size_t next = 0;
    bool fail_open = false;
    int closes = 0;
    std::vector<std::string> checked;

    void reset() { *this = {}; }

    void add(const char* name, unsigned char type = DT_LNK)
    {
        auto& entry = entries.emplace_back();
        entry.d_type = type;
        std::snprintf(entry.d_name, sizeof(entry.d_name), "%s", name);
    }
};

sysfs_mock& mock()
{
    static sysfs_mock instance;
    return instance;
}

sysfs_mock* sysfs_opendir(const char* path)
{
    CHECK(std::strcmp(path, "/sys/class/block") == 0);
    mock().next = 0;
    return mock().fail_open ? nullptr : &mock();
}

dirent* sysfs_readdir(sysfs_mock* dir)
{
    REQUIRE(dir == &mock());
    return dir->next < dir->entries.size() ? &dir->entries[dir->next++] : nullptr;
}

int sysfs_closedir(sysfs_mock* dir)
{
    REQUIRE(dir == &mock());
    ++dir->closes;
    return 0;
}

// emmc.h uses both "struct stat" and "stat(...)". Only the return code matters.
struct sysfs_stat {};
int sysfs_stat(const char* path, struct sysfs_stat*)
{
    mock().checked.emplace_back(path);
    return mock().checked.back() == "/sys/class/block/mmcblk0p1/device/cid" ? -1 : 0;
}

std::string attr_body(const std::string& _dev, const std::string& _attr)
{
    if (_dev == "emmcA" || _dev == "mmcblk0")
        return "A_" + _attr + "\n";
    if (_dev == "emmcB" || _dev == "mmcblk1")
        return "B_" + _attr + "\n";
    if (_dev == "emmcC")
        return "C_" + _attr + "\n";
    return "X_" + _attr + "\n";
}

bool missing_attr(const std::string& _dev, const std::string& _attr)
{
    if (_dev == "emmcB" && _attr == "serial")
        return true;               // optional attribute absent on device B
    if ((_dev == "emmcC" || _dev == "mmcblk2") && _attr == "cid")
        return true;               // required attribute absent on device C
    return false;
}

std::string text_of(const mmstrstk_t& _s)
{
    MemeString_Const_t cs = (MemeString_Const_t)&_s;
    const char* p = MemeString_cStr(cs);
    const MemeInteger_t n = MemeString_byteSize(cs);
    if (p == nullptr || n <= 0)
        return std::string();
    return std::string(p, (size_t)n);
}

const std::vector<const char*>& attribute_names()
{
    static const std::vector<const char*> names = {
        "cid", "csd", "oemid", "name", "serial", "manfid", "date", "type"
    };
    return names;
}

} // namespace

extern "C" FILE* mmupp_emmc_sysfs_fopen(const char* _path, const char* _mode)
{
    (void)_mode;
    const std::string path(_path != nullptr ? _path : "");
    mock().opened.push_back(path);

    const std::string prefix = "/sys/block/";
    const std::string marker = "/device/";
    if (path.rfind(prefix, 0) != 0)
        return nullptr;
    const auto marker_pos = path.find(marker, prefix.size());
    if (marker_pos == std::string::npos)
        return nullptr;

    const std::string dev = path.substr(prefix.size(), marker_pos - prefix.size());
    const std::string attr = path.substr(marker_pos + marker.size());
    if (missing_attr(dev, attr))
    {
        ++mock().null_returns;
        return nullptr;
    }

    const std::string body = attr_body(dev, attr);
    FILE* fp = std::tmpfile();
    if (fp == nullptr)
        return nullptr;
    std::fwrite(body.data(), 1, body.size(), fp);
    std::rewind(fp);
    return fp;
}

// Keep the fake directory handle and stat type local to the code under test.
#pragma push_macro("stat")
#undef stat
#define stat sysfs_stat
#define DIR sysfs_mock
#define opendir sysfs_opendir
#define readdir sysfs_readdir
#define closedir sysfs_closedir
#define fopen mmupp_emmc_sysfs_fopen
#include <mmutils/hardware/emmc.h>
#undef fopen
#undef closedir
#undef readdir
#undef opendir
#undef DIR
#pragma pop_macro("stat")

TEST_CASE("emmc list distinguishes an unavailable block directory from an empty one",
          "[hardware][emmc][sysfs]")
{
    mock().reset();
    size_t count = 42;
    SECTION("cannot open")
    {
        mock().fail_open = true;
        CHECK(mmu_get_emmc_info_list(nullptr, &count) == -1);
        CHECK(mock().closes == 0);
    }
    SECTION("empty")
    {
        CHECK(mmu_get_emmc_info_list(nullptr, &count) == 0);
        CHECK(mock().closes == 1);
    }
    CHECK(count == 0);
    CHECK(mock().opened.empty());
}

TEST_CASE("emmc list filters block entries and fills only successful reads within capacity",
          "[hardware][emmc][sysfs]")
{
    mock().reset();
    mock().add("mmcblk9", 0);  // not a symlink
    mock().add("sda");
    mock().add("mmcblk0p1");   // no device/cid
    mock().add("mmcblk0");
    mock().add("mmcblk2");     // cid exists at stat time but cannot be read
    mock().add("mmcblk1");

    SECTION("count ignores the input size and does not open attributes")
    {
        size_t count = 1;
        CHECK(mmu_get_emmc_info_list(nullptr, &count) == 0);
        CHECK(count == 3);
        CHECK(mock().opened.empty());
        const std::vector<std::string> expected = {
            "/sys/class/block/mmcblk0p1/device/cid", "/sys/class/block/mmcblk0/device/cid",
            "/sys/class/block/mmcblk2/device/cid", "/sys/class/block/mmcblk1/device/cid"
        };
        CHECK(mock().checked == expected);
    }
    SECTION("fill")
    {
        mmu_emmc_info info[3];
        for (auto& item : info)
            mmu_emmc_info_init(&item);
        SECTION("zero capacity")
        {
            size_t count = 0;
            CHECK(mmu_get_emmc_info_list(info, &count) == 0);
            CHECK(count == 0);
            CHECK(mock().opened.empty());
            CHECK(text_of(info[0].cid).empty());
        }
        SECTION("one slot")
        {
            size_t count = 1;
            CHECK(mmu_get_emmc_info_list(info, &count) == 0);
            CHECK(count == 1);
            CHECK(text_of(info[0].cid) == "A_cid");
            CHECK(text_of(info[1].cid).empty());
            CHECK(mock().null_returns == 0);
        }
        SECTION("a failed read leaves no gap")
        {
            size_t count = 3;
            CHECK(mmu_get_emmc_info_list(info, &count) == 0);
            CHECK(count == 2);
            CHECK(text_of(info[0].cid) == "A_cid");
            CHECK(text_of(info[1].cid) == "B_cid");
            CHECK(text_of(info[2].cid).empty());
            CHECK(mock().null_returns == 1);
        }
        for (auto& item : info)
            mmu_emmc_info_uninit(&item);
    }
    CHECK(mock().closes == 1);
}

//-----------------------------------------------------------------------------
// R11: device name copy / termination / validation
//-----------------------------------------------------------------------------

TEST_CASE("emmc device name is terminated at the explicit copied length", "[hardware][emmc][sysfs]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    // Explicit length, source buffer has no NUL terminator.
    char dev[7] = { 'm', 'm', 'c', 'b', 'l', 'k', '0' };
    mock().reset();
    CHECK(mmu_get_emmc_info(dev, sizeof(dev), &info) == 0);

    const std::vector<const char*>& attrs = attribute_names();
    REQUIRE(mock().opened.size() == attrs.size());
    for (size_t i = 0; i < attrs.size(); ++i)
    {
        const std::string expected = std::string("/sys/block/mmcblk0/device/") + attrs[i];
        CHECK(mock().opened[i] == expected);
    }

    // Explicit length shorter than the buffer's text: only _slen bytes count.
    const char longer[] = "mmcblk0TAIL";
    mock().reset();
    CHECK(mmu_get_emmc_info(longer, 7, &info) == 0);
    REQUIRE(mock().opened.size() == attrs.size());
    for (size_t i = 0; i < attrs.size(); ++i)
    {
        const std::string expected = std::string("/sys/block/mmcblk0/device/") + attrs[i];
        CHECK(mock().opened[i] == expected);
    }

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("emmc rejects empty and over-long device names", "[hardware][emmc][sysfs]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    // Empty name (length 0) is rejected without opening any sysfs path.
    mock().reset();
    CHECK(mmu_get_emmc_info("", 0, &info) == -2);
    CHECK(mock().opened.empty());

    char dev[7] = { 'm', 'm', 'c', 'b', 'l', 'k', '0' };
    mock().reset();
    CHECK(mmu_get_emmc_info(dev, 0, &info) == -2);
    CHECK(mock().opened.empty());

    // Exactly 127 bytes still fits with its terminator.
    const std::string max_name(127, 'm');
    mock().reset();
    CHECK(mmu_get_emmc_info(max_name.data(), max_name.size(), &info) == 0);
    REQUIRE(mock().opened.size() == attribute_names().size());
    for (size_t i = 0; i < attribute_names().size(); ++i)
    {
        const std::string expected =
            std::string("/sys/block/") + max_name + "/device/" + attribute_names()[i];
        CHECK(mock().opened[i] == expected);
    }

    // 128 bytes cannot be stored with a terminator: rejected, no path opened.
    const std::string cid_before = text_of(info.cid);
    const std::string serial_before = text_of(info.serial);
    const std::string too_long(128, 'n');
    mock().reset();
    CHECK(mmu_get_emmc_info(too_long.data(), too_long.size(), &info) == -2);
    CHECK(mock().opened.empty());

    const std::string far_too_long(200, 'o');
    mock().reset();
    CHECK(mmu_get_emmc_info(far_too_long.data(), far_too_long.size(), &info) == -2);
    CHECK(mock().opened.empty());

    // Rejected names must leave the previously filled struct untouched.
    CHECK(text_of(info.cid) == cid_before);
    CHECK(text_of(info.serial) == serial_before);

    mmu_emmc_info_uninit(&info);
}

//-----------------------------------------------------------------------------
// R12: reusing a struct must not keep optional fields from the previous device
//-----------------------------------------------------------------------------

TEST_CASE("emmc reusing a struct clears optional fields missing on the next device", "[hardware][emmc][sysfs]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    mock().reset();
    CHECK(mmu_get_emmc_info("emmcA", 5, &info) == 0);
    CHECK(text_of(info.cid) == "A_cid");
    CHECK(text_of(info.csd) == "A_csd");
    CHECK(text_of(info.serial) == "A_serial");

    // Device B has no "serial" attribute: the read fails but must be ignored,
    // and the reused field must be empty rather than keeping device A's serial.
    mock().reset();
    CHECK(mmu_get_emmc_info("emmcB", 5, &info) == 0);
    CHECK(mock().null_returns == 1);
    CHECK(text_of(info.cid) == "B_cid");
    CHECK(text_of(info.csd) == "B_csd");
    CHECK(text_of(info.serial).empty());
    CHECK(text_of(info.name) == "B_name");
    CHECK(text_of(info.date) == "B_date");
    CHECK(text_of(info.type) == "B_type");

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("emmc missing required attribute leaves previous contents untouched", "[hardware][emmc][sysfs]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    mock().reset();
    REQUIRE(mmu_get_emmc_info("emmcA", 5, &info) == 0);
    REQUIRE(text_of(info.cid) == "A_cid");
    REQUIRE(text_of(info.serial) == "A_serial");

    // Device C has no "cid": the whole read fails, so the previously filled
    // struct must stay exactly as it was.
    mock().reset();
    CHECK(mmu_get_emmc_info("emmcC", 5, &info) == -1);
    CHECK(mock().null_returns == 1);
    CHECK(mock().opened.size() == 1);
    CHECK(text_of(info.cid) == "A_cid");
    CHECK(text_of(info.csd) == "A_csd");
    CHECK(text_of(info.serial) == "A_serial");

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("emmc fresh struct with missing optional attribute leaves field empty", "[hardware][emmc][sysfs]")
{
    struct mmu_emmc_info fresh;
    std::memset(&fresh, 0xAB, sizeof(fresh));

    mock().reset();
    CHECK(mmu_get_emmc_info("emmcB", 5, &fresh) == 0);
    CHECK(fresh.st_size == sizeof(struct mmu_emmc_info));
    CHECK(fresh.removable == -1);
    CHECK(text_of(fresh.cid) == "B_cid");
    CHECK(text_of(fresh.serial).empty());

    mmu_emmc_info_uninit(&fresh);
}
