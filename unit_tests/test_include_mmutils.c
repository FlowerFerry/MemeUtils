/* Keep the C API usable from a C translation unit. The behavioral tests
 * include these headers from C++, which has different inline/linkage rules. */
#include <mmutils/fs/file_compare_src.h>
#include <mmutils/chksum/crc16_ccitt_false.h>
#include <mmutils/hardware/emmc.h>
#include <mmutils/hardware/disk/serial_number.h>
