
#ifndef MMUTILS_HARDWARE_EMMC_H_INCLUDED
#define MMUTILS_HARDWARE_EMMC_H_INCLUDED

#include <meme/string.h>
#include <mego/predef/os/linux.h>
#include <mego/predef/os/windows.h>
#include <mego/predef/symbol/inline.h>
#include <mego/util/math.h>

#if MEGO_OS__LINUX__AVAILABLE
# include <stdio.h>
# include <string.h>
# include <dirent.h>
# include <sys/stat.h>
# include <limits.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

//! @struct mmu_emmc_info
//! @brief 用于存储 eMMC 信息的数据结构。
struct mmu_emmc_info
{
    uint32_t st_size;
    mmstrstk_t cid;

    //! @var csd
    //! @brief 卡片特性描述符 (Card-Specific Data)。
    mmstrstk_t csd;
    mmstrstk_t oemid;
    mmstrstk_t name;
    mmstrstk_t serial;
    mmstrstk_t manfid;
    mmstrstk_t date;

    //! @var type
    //! @brief 卡片类型，例如 "MMC", "SD", "SDIO"。
    mmstrstk_t type; 

    //! @var removable
    //! @brief 是否是可移动设备，-1 表示未知，0 表示不可移动，1 表示可移动。
    int8_t removable;
};

MG_CAPI_INLINE void mmu_emmc_info_init(struct mmu_emmc_info* _info)
{
    _info->st_size = sizeof(struct mmu_emmc_info);
    mmstrstk_init(&_info->cid);
    mmstrstk_init(&_info->csd);
    mmstrstk_init(&_info->oemid);
    mmstrstk_init(&_info->name);
    mmstrstk_init(&_info->serial);
    mmstrstk_init(&_info->manfid);
    mmstrstk_init(&_info->date);
    mmstrstk_init(&_info->type);

    _info->removable = -1;
}

MG_CAPI_INLINE void mmu_emmc_info_uninit(struct mmu_emmc_info* _info)
{
    mmstrstk_uninit(&_info->cid);
    mmstrstk_uninit(&_info->csd);
    mmstrstk_uninit(&_info->oemid);
    mmstrstk_uninit(&_info->name);
    mmstrstk_uninit(&_info->serial);
    mmstrstk_uninit(&_info->manfid);
    mmstrstk_uninit(&_info->date);
    mmstrstk_uninit(&_info->type);
}

#if MEGO_OS__LINUX__AVAILABLE
//! @brief Read one /sys/block/<dev>/device/<attr> value into @p _out.
//! @param _out Must already be an initialised mmstrstk_t.
//! @return 0 on success; non-zero when the attribute is missing, empty, or the
//!         assignment into @p _out failed.
//!
//! This is the single implementation of the "open sysfs attribute -> read ->
//! strip the line ending -> assign" sequence that used to be copied eight times.
MG_CAPI_INLINE int mmu_emmc_read_sysfs_attr(const char* _dev, const char* _attr, mmstrstk_t* _out)
{
    char path[PATH_MAX];
    char buf[512];
    FILE* fp = NULL;
    size_t len = 0;

    snprintf(path, sizeof(path), "/sys/block/%s/device/%s", _dev, _attr);

    fp = fopen(path, "r");
    if (fp == NULL) {
        return -1;
    }

    len = fread(buf, 1, sizeof(buf), fp);
    fclose(fp);
    if (len == 0 || len >= sizeof(buf)) {
        return -1;
    }

    // Strip the trailing line ending.
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
        --len;
    }
    if (len == 0) {
        return -1;
    }

    return mmstrstk_assign_by_utf8(_out, (const mmbyte_t*)buf, (mmint_t)len);
}
#endif // MEGO_OS__LINUX__AVAILABLE

//! @brief 获取指定设备的 eMMC 信息。
//!
//! @param _device_name 设备名称字符串。
//! @param _slen 设备名称字符串的长度。
//! @param _info 指向要填充的 mmu_emmc_info 结构体的指针。可以指向未初始化的内存：
//!              st_size 与当前结构体大小不一致时，本函数会先调用
//!              mmu_emmc_info_init() 初始化；若调用方已初始化过则沿用原有字段，
//!              复用一个结构体时旧内容会被正常释放而不是泄漏。
//! @return 0 表示成功；-1 表示失败；-2 表示参数非法（NULL、空名称或名称过长）。
MG_CAPI_INLINE int mmu_get_emmc_info(const char* _device_name, size_t _slen, struct mmu_emmc_info* _info)
{
    if (_device_name == NULL || _info == NULL) {
        return -2;
    }

#if MEGO_OS__LINUX__AVAILABLE
    char name[128];
    struct mmu_emmc_info temp;

    // The name is copied with its explicit length and must fit together with
    // the trailing NUL; reject empty or over-long device names.
    if (_slen == 0 || _slen >= sizeof(name)) {
        return -2;
    }

    // A caller may hand over a fresh, never-initialised struct: its st_size then
    // does not match this build's layout, so initialise it here. When the caller
    // did call mmu_emmc_info_init() the field already matches and is left alone,
    // so reusing a struct releases its old strings instead of leaking them.
    if (_info->st_size != (uint32_t)sizeof(struct mmu_emmc_info)) {
        mmu_emmc_info_init(_info);
    }

    // The source need not be NUL-terminated; copy exactly _slen bytes and
    // terminate at the copied length, not at the end of the fixed buffer.
    memcpy(name, _device_name, _slen);
    name[_slen] = '\0';

    // Read the whole result into a temporary, initialised struct so that a
    // missing optional attribute stays empty instead of keeping stale values
    // from a previously read device. Only replace _info on success.
    mmu_emmc_info_init(&temp);

    if (mmu_emmc_read_sysfs_attr(name, "cid", &temp.cid) != 0) {
        mmu_emmc_info_uninit(&temp);
        return -1;
    }

    // The remaining attributes are optional: a missing one leaves the field an
    // empty string instead of whatever the caller's memory happened to contain.
    (void)mmu_emmc_read_sysfs_attr(name, "csd",    &temp.csd);
    (void)mmu_emmc_read_sysfs_attr(name, "oemid",  &temp.oemid);
    (void)mmu_emmc_read_sysfs_attr(name, "name",   &temp.name);
    (void)mmu_emmc_read_sysfs_attr(name, "serial", &temp.serial);
    (void)mmu_emmc_read_sysfs_attr(name, "manfid", &temp.manfid);
    (void)mmu_emmc_read_sysfs_attr(name, "date",   &temp.date);
    (void)mmu_emmc_read_sysfs_attr(name, "type",   &temp.type);

    // Release the previous contents, then move the temporary's strings into
    // the caller's struct (ownership of the bytes moves with the copy; temp is
    // not uninitialised afterwards).
    mmu_emmc_info_uninit(_info);
    *_info = temp;

    return 0;
#else
    (void)_slen;
    return -1;
#endif
}

//! @brief 获取系统中所有 eMMC 设备的信息列表。
//!
//! @param _info 指向 mmu_emmc_info 结构体数组的指针，用于存储获取到的信息。
//!              传 NULL 表示只统计数量，不填充任何结构体。
//! @param[in,out] _size 填充模式：入参是数组容量，出参是实际写入的数量；
//!                      计数模式（_info 为 NULL）：入参被忽略，出参是设备总数。
//! @return 0 表示成功；-1 表示无法打开 /sys/class/block；-2 表示参数非法。
MG_CAPI_INLINE int mmu_get_emmc_info_list(struct mmu_emmc_info* _info, size_t* _size)
{
    if (_size == NULL) {
        return -2;
    }

#if MEGO_OS__LINUX__AVAILABLE
    struct dirent* ent = NULL;
    DIR* dir = NULL;
    size_t count = 0;
    size_t capacity = (_info != NULL) ? *_size : 0;

    dir = opendir("/sys/class/block");
    if (dir == NULL) {
        *_size = 0;
        return -1;
    }

    while ((ent = readdir(dir)) != NULL)
    {
        char path[PATH_MAX];
        struct stat st;

        if (ent->d_type != DT_LNK) {
            continue;
        }
        if (strncmp(ent->d_name, "mmcblk", 6) != 0) {
            continue;
        }

        snprintf(path, sizeof(path), "/sys/class/block/%s/device/cid", ent->d_name);
        if (stat(path, &st) != 0) {
            continue;
        }

        // Counting mode: report how many devices exist.
        if (_info == NULL) {
            ++count;
            continue;
        }

        // Fill mode: stop once the caller's array is full.
        if (count >= capacity) {
            break;
        }

        if (mmu_get_emmc_info(ent->d_name, strlen(ent->d_name), &_info[count]) == 0) {
            ++count;
        }
    }

    closedir(dir);

    // In fill mode: number actually written. In counting mode: device total.
    *_size = count;
    return 0;
#else
    (void)_info;
    return -1;
#endif
}

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // !MMUTILS_HARDWARE_EMMC_H_INCLUDED
