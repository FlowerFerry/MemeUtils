#include <catch2/catch_test_macros.hpp>

#include <mmutils/hardware/emmc.h>

#include <cstring>

namespace {

// Every string field of a freshly initialised mmu_emmc_info must be empty.
void check_all_strings_empty(const struct mmu_emmc_info& _info)
{
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.cid) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.csd) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.oemid) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.name) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.serial) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.manfid) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.date) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&_info.type) == 0);
}

} // namespace

TEST_CASE("mmu_emmc_info_init fills the version field and clears every string", "[hardware][emmc]")
{
    struct mmu_emmc_info info;
    std::memset(&info, 0xAB, sizeof(info));

    mmu_emmc_info_init(&info);

    CHECK(info.st_size == sizeof(struct mmu_emmc_info));
    CHECK(info.removable == -1);
    check_all_strings_empty(info);

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("mmu_emmc_info_init makes the strings assignable and uninit releases them", "[hardware][emmc]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    const char* text = "CID0123456789";
    REQUIRE(mmstrstk_assign_by_utf8(&info.cid, (const mmbyte_t*)text,
                                   (mmint_t)std::strlen(text)) == 0);
    CHECK(MemeString_byteSize((MemeString_Const_t)&info.cid) == (MemeInteger_t)std::strlen(text));

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("emmc api rejects null arguments", "[hardware][emmc]")
{
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    CHECK(mmu_get_emmc_info(NULL, 0, &info) == -2);
    CHECK(mmu_get_emmc_info("mmcblk0", 7, NULL) == -2);
    CHECK(mmu_get_emmc_info_list(&info, NULL) == -2);

    mmu_emmc_info_uninit(&info);
}

TEST_CASE("mmu_get_emmc_info reports failure off Linux", "[hardware][emmc]")
{
#if !MEGO_OS__LINUX__AVAILABLE
    struct mmu_emmc_info info;
    mmu_emmc_info_init(&info);

    size_t capacity = 1;
    CHECK(mmu_get_emmc_info("mmcblk0", 7, &info) == -1);
    CHECK(mmu_get_emmc_info_list(&info, &capacity) == -1);

    mmu_emmc_info_uninit(&info);
#endif
}

TEST_CASE("mmu_get_emmc_info accepts a never-initialised struct", "[hardware][emmc]")
{
#if MEGO_OS__LINUX__AVAILABLE
    // Never initialised, and poisoned so that every mmstrstk_t looks like a
    // "large" string: writing into it without initialising first would release a
    // wild pointer.  st_size does not match the layout either.
    struct mmu_emmc_info info;
    std::memset(&info, 0x03, sizeof(info));

    // The device does not exist, so the call fails -- but it must get that far
    // without touching the poisoned string objects.
    CHECK(mmu_get_emmc_info("no_such_emmc_device", 19, &info) == -1);

    // The function initialised the struct before using it.
    CHECK(info.st_size == sizeof(struct mmu_emmc_info));
    CHECK(info.removable == -1);

    // Safe only because the fields are valid objects now.
    mmu_emmc_info_uninit(&info);
#endif
}

TEST_CASE("mmu_get_emmc_info_list writes the count back", "[hardware][emmc]")
{
#if MEGO_OS__LINUX__AVAILABLE
    // Counting mode: the incoming value must be ignored, not accumulated.
    size_t count = 12345;
    CHECK(mmu_get_emmc_info_list(NULL, &count) == 0);
    CHECK(count != 12345);
    CHECK(count < 1000);

    // Fill mode with zero capacity: nothing is written, and the count comes back.
    struct mmu_emmc_info one;
    mmu_emmc_info_init(&one);
    size_t capacity = 0;
    CHECK(mmu_get_emmc_info_list(&one, &capacity) == 0);
    CHECK(capacity == 0);
    mmu_emmc_info_uninit(&one);
#endif
}
