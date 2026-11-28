/* Compile-time smoke test for <mmutils/hardware/disk/serial_number.h>.
 *
 * Most of that header is guarded by MG_OS__LINUX_AVAIL, so the Windows builds
 * never compile it and it can rot unnoticed. Including it from a dedicated
 * translation unit makes the Linux CI jobs compile the whole branch for real.
 *
 * Nothing is called on purpose: mmuhw_get_disk_serial_number() opens a real
 * block device, which a build machine does not have. Being compiled is the
 * whole point of this file, so the CI step uses -fsyntax-only.
 */
#include <mmutils/hardware/disk/serial_number.h>
