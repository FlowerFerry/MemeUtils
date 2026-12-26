#if defined(_WIN32) || defined(__linux__)

// Pull in the platform's socket types through the public header itself.
#include <mmutilspp/net/cmsghdr.hpp>
#include <catch2/catch_test_macros.hpp>
#include <new>

using mmupp::net::cmsghdr_ptr;

TEST_CASE("cmsghdr_ptr follows aligned messages and stops at the control buffer end", "[net][cmsghdr]") {
    // A one-byte payload leaves padding between the two native headers.
    alignas(cmsghdr) unsigned char control[2 * CMSG_SPACE(1)]{};
#if defined(_WIN32)
    WSAMSG msg{};
    msg.Control.buf = reinterpret_cast<char*>(control);
    msg.Control.len = sizeof(control);
#else
    msghdr msg{};
    msg.msg_control = control;
    msg.msg_controllen = sizeof(control);
#endif
    auto* first = new (control) cmsghdr{};
    auto* second = new (control + CMSG_SPACE(1)) cmsghdr{};
    first->cmsg_len = second->cmsg_len = CMSG_LEN(1);
    first->cmsg_type = 1;
    second->cmsg_type = 2;

    cmsghdr_ptr current(first);
    REQUIRE(current);
    CHECK_FALSE(current.is_null());
    CHECK(&*current == first);
    CHECK(current.data() == static_cast<void*>(control + CMSG_LEN(0)));

    const auto next = current.next(&msg);
    REQUIRE(next.get() == second);
    CHECK(next->cmsg_type == 2);
    CHECK(current->cmsg_type == 1);
    CHECK(next.next(&msg).is_null());

    current.self_next(&msg);
    REQUIRE(current == next);
    current.self_next(&msg);
    CHECK_FALSE(current);
    CHECK(current == cmsghdr_ptr(nullptr));
}

#endif
