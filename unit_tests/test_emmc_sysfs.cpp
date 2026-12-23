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
// and replace the fopen() calls made by mmu_emmc_read_sysfs_attr() with an
// in-memory fake sysfs that records every generated path.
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

extern "C" FILE* mmupp_emmc_sysfs_fopen(const char* _path, const char* _mode);
#define fopen mmupp_emmc_sysfs_fopen

#include <mmutils/hardware/emmc.h>

#undef fopen

#if defined(_WIN32)
// Referenced only by the unused mmu_get_emmc_info_list(); stubs keep Windows
// debug links happy.
extern "C" DIR* opendir(const char*) { return nullptr; }
extern "C" struct dirent* readdir(DIR*) { return nullptr; }
extern "C" int closedir(DIR*) { return 0; }
#endif

namespace {

struct sysfs_mock
{
    std::vector<std::string> opened;
    int null_returns = 0;

    void reset()
    {
        opened.clear();
        null_returns = 0;
    }
};

sysfs_mock& mock()
{
    static sysfs_mock instance;
    return instance;
}

std::string attr_body(const std::string& _dev, const std::string& _attr)
{
    if (_dev == "emmcA")
        return "A_" + _attr + "\n";
    if (_dev == "emmcB")
        return "B_" + _attr + "\n";
    if (_dev == "emmcC")
        return "C_" + _attr + "\n";
    return "X_" + _attr + "\n";    // generic device such as "mmcblk0"
}

bool missing_attr(const std::string& _dev, const std::string& _attr)
{
    if (_dev == "emmcB" && _attr == "serial")
        return true;               // optional attribute absent on device B
    if (_dev == "emmcC" && _attr == "cid")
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
