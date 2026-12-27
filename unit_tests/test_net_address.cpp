#if defined(_WIN32) || defined(__linux__)

// Keep in_addr.hpp first to exercise its Winsock include order.
#include <mmutilspp/net/in_addr.hpp>
#include <mmutilspp/net/address.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <iterator>
#include <string>
#include <vector>

using mmupp::net::address;
using mmupp::net::address_type;
using mmupp::net::in04_addr;
using mmupp::net::in06_addr;
using ip_address = mmupp::net::in_addr;

TEST_CASE("address trims and reclassifies its data without resolving domains", "[net][address]") {
    address addr;
    CHECK(addr.str() == "127.0.0.1");
    CHECK(addr.type() == address_type::ipv4);
    CHECK(addr.is_ip_format());
    CHECK_FALSE(addr.is_domain_format());

    std::vector<memepp::string> labels;
    addr.split_domain(std::back_inserter(labels));
    CHECK(labels.empty());

    addr.set_data("  www..example.test  ");
    CHECK(addr.str() == "www..example.test");
    CHECK(addr.type() == address_type::domain);
    CHECK(addr.is_domain_format());
    CHECK_FALSE(addr.is_ip_format());
    addr.split_domain(std::back_inserter(labels));
    REQUIRE(labels.size() == 4);
    CHECK(labels[0] == "www");
    CHECK(labels[1].empty());
    CHECK(labels[2] == "example");
    CHECK(labels[3] == "test");

    sockaddr_storage storage{};
    CHECK_FALSE(addr.to_sockaddr_storage(443, &storage));
    addr.set_data(" ::1 ");
    CHECK(addr.type() == address_type::ipv6);
    CHECK(addr.is_ip_format());
    CHECK_FALSE(addr.is_domain_format());
}

TEST_CASE("address writes the family, port and address in socket format", "[net][address]") {
    sockaddr_storage storage{};
    const address v4(" 192.0.2.1 ");
    REQUIRE(v4.to_sockaddr_storage(0x1234, &storage));
    sockaddr_in sin{};
    std::memcpy(&sin, &storage, sizeof(sin));
    CHECK(sin.sin_family == AF_INET);
    CHECK(ntohs(sin.sin_port) == 0x1234);
    CHECK(ntohl(sin.sin_addr.s_addr) == 0xc0000201u);

    const address v6("2001:db8::42");
    REQUIRE(v6.to_sockaddr_storage(443, &storage));
    sockaddr_in6 sin6{};
    std::memcpy(&sin6, &storage, sizeof(sin6));
    CHECK(sin6.sin6_family == AF_INET6);
    CHECK(ntohs(sin6.sin6_port) == 443);
    const unsigned char expected[16] = {0x20, 1, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x42};
    CHECK(std::memcmp(sin6.sin6_addr.s6_addr, expected, sizeof(expected)) == 0);
}

TEST_CASE("mapped addresses compare as IPv4 but use IPv6 sockets", "[net][address]") {
    const address v4("192.0.2.1");
    for (const char* text : {"::ffff:192.0.2.1", "::FFFF:192.0.2.1"}) {
        CAPTURE(text);
        const address mapped(text);
        CHECK(mapped.type() == address_type::ipv6_with_ipv4);
        CHECK(mapped.is_ip_format());
        CHECK(mapped == v4);
        CHECK(v4 == mapped);
        CHECK(mapped != address("192.0.2.2"));
        sockaddr_storage storage{};
        REQUIRE(mapped.to_sockaddr_storage(0, &storage));
        CHECK(storage.ss_family == AF_INET6);
    }
}

TEST_CASE("IPv4 wrappers respect the bounds of a string view and preserve raw bytes", "[net][in_addr]") {
    const memepp::string_view host("192.0.2.1:443", 9);
    const in04_addr v4(host);
    CHECK(ntohl(v4.raw().s_addr) == 0xc0000201u);
    CHECK(in04_addr::from(v4.raw()).to<memepp::string>() == "192.0.2.1");

    const auto ip = ip_address::from(host);
    CHECK(ip.family() == AF_INET);
    REQUIRE(ip.ipv4raw() != nullptr);
    CHECK(ip.ipv4raw()->s_addr == v4.raw().s_addr);
    CHECK(ip.ipv6raw() == nullptr);
    CHECK(ip.to<std::string>() == "192.0.2.1");
    CHECK(ip.to<::in_addr>().s_addr == v4.raw().s_addr);
}

TEST_CASE("IPv4 to IPv6 mapping includes the ffff prefix even for 0.0.0.0", "[net][in_addr]") {
    for (const char* text : {"0.0.0.0", "192.0.2.1", "255.255.255.255"}) {
        CAPTURE(text);
        const auto v4 = in04_addr::from(std::string(text));
        REQUIRE(v4.to<std::string>() == text);
        const auto ip = ip_address::from(v4.to<::in_addr>());
        unsigned char expected[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        std::memcpy(expected + 12, &v4.raw().s_addr, 4);
        for (const auto& mapped : {v4.to<::in6_addr>(), ip.to<::in6_addr>()}) {
            CHECK(std::memcmp(mapped.s6_addr, expected, sizeof(expected)) == 0);
        }
    }
}

TEST_CASE("native IPv4 mapping matches the system parser for each address bit", "[net][in_addr]") {
    for (unsigned bit = 0; bit < 32; ++bit) {
        CAPTURE(bit);
        ::in_addr raw{};
        raw.s_addr = htonl(1u << bit);
        const in04_addr v4(raw);
        const ip_address ip(raw);
        const std::string text = "::ffff:" + v4.to<std::string>();
        ::in6_addr expected{};
        REQUIRE(inet_pton(AF_INET6, text.c_str(), &expected) == 1);
        for (const auto& mapped : {v4.to<::in6_addr>(), ip.to<::in6_addr>()}) {
            CHECK(std::memcmp(mapped.s6_addr, expected.s6_addr, sizeof(expected.s6_addr)) == 0);
        }
    }
}

TEST_CASE("IPv6 round trips through native and string forms without an IPv4 alias", "[net][in_addr]") {
    const auto v6 = in06_addr::from(memepp::string("2001:db8::42"));
    const auto raw = v6.to<::in6_addr>();
    CHECK(in06_addr(raw).to<std::string>() == "2001:db8::42");
    const auto ip = ip_address::from(raw);
    CHECK(ip.family() == AF_INET6);
    CHECK(ip.ipv4raw() == nullptr);
    REQUIRE(ip.ipv6raw() != nullptr);
    CHECK(ip.to<::in_addr>().s_addr == 0);
    CHECK(ip.to<memepp::string>() == "2001:db8::42");
    const auto parsed = ip_address("2001:db8::42").to<::in6_addr>();
    CHECK(std::memcmp(ip.ipv6raw(), &parsed, sizeof(parsed)) == 0);
}

TEST_CASE("invalid IP input has no family and converts to empty or zero values", "[net][in_addr]") {
    CHECK(in04_addr("::1").to<std::string>() == "0.0.0.0");
    CHECK(in06_addr::from("192.0.2.1").to<std::string>() == "::");
    for (const auto& ip : {ip_address{}, ip_address("256.0.0.1"), ip_address::from("::g")}) {
        CHECK(ip.family() == -1);
        CHECK(ip.ipv4raw() == nullptr);
        CHECK(ip.ipv6raw() == nullptr);
        CHECK(ip.to<std::string>().empty());
        CHECK(ip.to<memepp::string>().empty());
        CHECK(ip.to<::in_addr>().s_addr == 0);
        const auto raw = ip.to<::in6_addr>();
        const ::in6_addr zero{};
        CHECK(std::memcmp(&raw, &zero, sizeof(raw)) == 0);
    }
}

#endif
