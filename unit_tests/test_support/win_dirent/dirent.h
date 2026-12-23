#ifndef MMUPP_TEST_WIN_DIRENT_H
#define MMUPP_TEST_WIN_DIRENT_H

// Minimal <dirent.h> stand-in for Windows builds of test_emmc_sysfs.cpp.
// That test forces the Linux-only branch of mmutils/hardware/emmc.h (which
// includes <dirent.h> for mmu_get_emmc_info_list); only the fields the header
// parses and the three function declarations are needed.
#ifdef __cplusplus
extern "C" {
#endif

#ifndef DT_LNK
#define DT_LNK 10
#endif

struct dirent
{
    unsigned char d_type;
    char d_name[260];
};

typedef struct mmupp_test_dir_stream DIR;

DIR* opendir(const char* _name);
struct dirent* readdir(DIR* _dir);
int closedir(DIR* _dir);

#ifdef __cplusplus
}
#endif

#endif // !MMUPP_TEST_WIN_DIRENT_H
