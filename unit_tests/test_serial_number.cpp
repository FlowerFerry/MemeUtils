#include <catch2/catch_test_macros.hpp>

#include <memepp/string.hpp>
#include <mego/predef/os/linux.h>
#include <mego/predef/symbol/inline.h>

#include <cstring>
#include <string>

#if MG_OS__LINUX_AVAIL
// Load the real declarations before redirecting just the calls in the header.
#include <fcntl.h>
#include <scsi/scsi.h>
#include <scsi/sg.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace {

struct disk_mock
{
    int fd = 17;
    int ioctl_result = 0;
    unsigned int info = SG_INFO_OK;
    std::string serial;
    std::string calls;
};

disk_mock disk;

int disk_open(const char* path, int flags)
{
    disk.calls += "open";
    CHECK(std::strcmp(path, "/dev/mock") == 0);
    CHECK((flags & O_ACCMODE) == O_RDONLY);
    return disk.fd;
}

int disk_ioctl(int fd, unsigned long request, sg_io_hdr* io)
{
    disk.calls += " ioctl";
    CHECK(fd == disk.fd);
    CHECK(request == SG_IO);
    REQUIRE(io != nullptr);
    CHECK(io->interface_id == 'S');
    CHECK(io->dxfer_direction == SG_DXFER_FROM_DEV);
    REQUIRE(io->cmdp != nullptr);
    const unsigned char inquiry[] = { INQUIRY, 1, 0x80, 0, 255, 0 };
    REQUIRE(io->cmd_len == sizeof(inquiry));
    CHECK(std::memcmp(io->cmdp, inquiry, sizeof(inquiry)) == 0);
    REQUIRE(io->dxferp != nullptr);
    REQUIRE(io->dxfer_len == 255);
    REQUIRE(disk.serial.size() <= io->dxfer_len - 4);

    auto* data = static_cast<unsigned char*>(io->dxferp);
    data[1] = 0x80;
    data[3] = static_cast<unsigned char>(disk.serial.size());
    std::memcpy(data + 4, disk.serial.data(), disk.serial.size());
    // A nonzero byte outside the reported page must not become part of the ID.
    if (4 + disk.serial.size() < io->dxfer_len)
        data[4 + disk.serial.size()] = '!';
    io->info = disk.info;
    return disk.ioctl_result;
}

int disk_close(int fd)
{
    disk.calls += " close";
    CHECK(fd == disk.fd);
    return 0;
}

} // namespace

#undef MG_CAPI_INLINE
#define MG_CAPI_INLINE static
#define open disk_open
#define ioctl disk_ioctl
#define close disk_close
#include <mmutils/hardware/disk/serial_number.h>
#undef close
#undef ioctl
#undef open

TEST_CASE("Disk serial inquiry uses the VPD page length and normalises its bytes",
          "[hardware][serial_number]")
{
    disk = {};
    std::string expected;
    SECTION("spaces and control bytes are removed and colons are escaped")
    {
        constexpr char raw[] = " A\tB:\0C:9\n ";
        disk.serial.assign(raw, sizeof(raw) - 1);
        expected = "AB;C;9";
    }
    SECTION("empty page") { disk.serial.clear(); }
    SECTION("only padding") { disk.serial = " \t\r\n"; }
    SECTION("a direct I/O flag is not an error and descriptor zero is valid")
    {
        disk.fd = 0;
        disk.info = SG_INFO_DIRECT_IO;
        disk.serial = "SN-001";
        expected = "SN-001";
    }
    SECTION("the payload fills all bytes after the four-byte header")
    {
        disk.serial = std::string(250, 'X') + 'Z';
        expected = disk.serial;
    }

    const memepp::string serial(mmuhw_get_disk_serial_number("/dev/mock", 9));
    CHECK(std::string(serial.data(), serial.size()) == expected);
    CHECK(disk.calls == "open ioctl close");
}

TEST_CASE("Disk serial failure returns an empty string and closes only an opened device",
          "[hardware][serial_number]")
{
    disk = {};
    disk.serial = "ignored";
    SECTION("open fails") { disk.fd = -1; }
    SECTION("ioctl fails") { disk.ioctl_result = -1; }
    SECTION("device reports an error") { disk.info = SG_INFO_CHECK; }

    const memepp::string serial(mmuhw_get_disk_serial_number("/dev/mock", 9));
    CHECK(serial.empty());
    CHECK(disk.calls == (disk.fd < 0 ? "open" : "open ioctl close"));
}

#else
#include <mmutils/hardware/disk/serial_number.h>

TEST_CASE("Disk serial is empty on unsupported platforms", "[hardware][serial_number]")
{
    const memepp::string serial(mmuhw_get_disk_serial_number("/dev/mock", 9));
    CHECK(serial.empty());
}
#endif
