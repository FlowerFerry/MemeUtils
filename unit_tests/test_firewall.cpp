#include <catch2/catch_test_macros.hpp>

#if defined(_WIN32)

#include <mego/util/os/windows/windows_simplify.h>
#include <objbase.h>
#include <netfw.h>

#include <string>
#include <type_traits>

namespace {

struct fake_rule
{
    int releases = 0;
    std::wstring name, filename;
    long protocol = -1, profiles = 0;
    NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
    VARIANT_BOOL enabled = VARIANT_FALSE;
    bool reject_all_profiles = false;

    void Release() { ++releases; }
    HRESULT put_Name(BSTR s) { name = s; return S_OK; }
    HRESULT put_ApplicationName(BSTR s) { filename = s; return S_OK; }
    HRESULT put_Protocol(long v) { protocol = v; return S_OK; }
    HRESULT put_Action(NET_FW_ACTION v) { action = v; return S_OK; }
    HRESULT put_Enabled(VARIANT_BOOL v) { enabled = v; return S_OK; }
    HRESULT put_Profiles(long v)
    {
        if (reject_all_profiles && v != NET_FW_PROFILE2_PRIVATE)
            return E_INVALIDARG;
        profiles = v;
        return S_OK;
    }
};

struct fake_rules
{
    int releases = 0, adds = 0;
    HRESULT lookup = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    HRESULT add_result = S_OK;
    std::wstring queried_name;
    fake_rule rule;

    void Release() { ++releases; }
    HRESULT Item(BSTR name, fake_rule** out)
    {
        queried_name = name;
        *out = SUCCEEDED(lookup) ? &rule : nullptr;
        return lookup;
    }
    HRESULT Add(fake_rule* value)
    {
        ++adds;
        return value == &rule ? add_result : E_INVALIDARG;
    }
};

struct fake_policy
{
    int releases = 0;
    fake_rules rules;

    void Release() { ++releases; }
    HRESULT get_CurrentProfileTypes(long* out) { *out = NET_FW_PROFILE2_PRIVATE; return S_OK; }
    HRESULT get_Rules(fake_rules** out) { *out = &rules; return S_OK; }
};

struct fake_com
{
    int inits = 0, uninits = 0, rule_creations = 0;
    DWORD flags = 0;
    HRESULT init_result = S_OK;
    bool fail_policy = false, fail_rule = false;
    fake_policy policy;

    HRESULT initialize(DWORD mode)
    {
        ++inits;
        flags = mode;
        return init_result;
    }
    HRESULT create(REFCLSID clsid, void** out)
    {
        *out = nullptr;
        if (clsid == __uuidof(NetFwPolicy2) && !fail_policy)
            *out = &policy;
        if (clsid == __uuidof(NetFwRule) && !fail_rule) {
            ++rule_creations;
            *out = &policy.rules.rule;
        }
        return *out ? S_OK : E_FAIL;
    }
} mock;

} // namespace

// Redirect only the wrapper's calls, after the SDK declarations. Neither COM
// activation nor access to the machine's actual firewall policy is possible.
#define CoInitializeEx(reserved, mode) mock.initialize(mode)
#define CoUninitialize() (++mock.uninits)
#define CoCreateInstance(clsid, outer, context, iid, out) mock.create(clsid, out)
#define INetFwPolicy2 fake_policy
#define INetFwRules fake_rules
#define INetFwRule fake_rule
#include <mmutilspp/util/os/win/firewall.h>
#undef INetFwRule
#undef INetFwRules
#undef INetFwPolicy2
#undef CoCreateInstance
#undef CoUninitialize
#undef CoInitializeEx

using mmupp::util::os::win::com_env;
using mmupp::util::os::win::firewall;

static_assert(!std::is_copy_constructible_v<com_env> && !std::is_copy_assignable_v<com_env>);
static_assert(!std::is_copy_constructible_v<firewall> && !std::is_copy_assignable_v<firewall>);

TEST_CASE("com_env balances S_OK and S_FALSE but not a failed initialization", "[win][com]")
{
    mock = {};
    {
        com_env outer;
        CHECK(mock.flags == (COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE));
        mock.init_result = S_FALSE;
        {
            com_env nested(COINIT_MULTITHREADED);
            CHECK(mock.flags == COINIT_MULTITHREADED);
            CHECK(mock.uninits == 0);
        }
        CHECK(mock.uninits == 1);
        mock.init_result = RPC_E_CHANGED_MODE;
        {
            com_env incompatible(COINIT_APARTMENTTHREADED);
            CHECK(mock.flags == COINIT_APARTMENTTHREADED);
        }
        CHECK(mock.uninits == 1);
    }
    CHECK(mock.inits == 3);
    CHECK(mock.uninits == 2);
}

TEST_CASE("firewall releases each policy once across retries and explicit teardown", "[win][firewall]")
{
    mock = {};
    mock.fail_policy = true;
    {
        firewall fw;
        REQUIRE_FALSE(fw.valid());
        CHECK(fw.add_app_full_allowed("app.exe", "test").code() == MGEC__INVALID_HANDLE);
        mock.fail_policy = false;
        REQUIRE(fw.init().ok());
        REQUIRE(fw.valid());
        REQUIRE(fw.init().ok());
        CHECK(mock.policy.releases == 1);

        mock.fail_policy = true;
        CHECK(fw.init().code() == MGEC__ERR);
        CHECK_FALSE(fw.valid());
        CHECK(mock.policy.releases == 2);

        mock.fail_policy = false;
        REQUIRE(fw.init().ok());
        fw.uninit();
        fw.uninit();
        CHECK_FALSE(fw.valid());
        CHECK(mock.policy.releases == 3);
        REQUIRE(fw.init().ok());
    }
    CHECK(mock.policy.releases == 4);
    CHECK(mock.uninits == 1);
}

TEST_CASE("firewall creates an enabled rule for a missing application", "[win][firewall]")
{
    mock = {};
    firewall fw;
    auto& rules = mock.policy.rules;
    auto& rule = rules.rule;
    long expected_profiles = NET_FW_PROFILE2_PUBLIC | NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_DOMAIN;
    SECTION("all profiles") {}
    SECTION("fall back to the current profiles when the full mask is rejected") {
        rule.reject_all_profiles = true;
        expected_profiles = NET_FW_PROFILE2_PRIVATE;
    }
    REQUIRE(fw.add_app_full_allowed(u8"C:\\应用.exe", u8"测试").ok());
    CHECK(rules.queried_name == L"测试");
    CHECK(rule.name == L"测试");
    CHECK(rule.filename == L"C:\\应用.exe");
    CHECK(rule.protocol == NET_FW_IP_PROTOCOL_ANY);
    CHECK(rule.action == NET_FW_ACTION_ALLOW);
    CHECK(rule.enabled == VARIANT_TRUE);
    CHECK(rule.profiles == expected_profiles);
    CHECK(rules.adds == 1);
    CHECK(rule.releases == 1);
    CHECK(rules.releases == 1);
}

TEST_CASE("firewall reports rule errors and releases only acquired references", "[win][firewall]")
{
    mock = {};
    firewall fw;
    auto& rules = mock.policy.rules;
    int error = MGEC__ERR, releases = 0, adds = 0;
    SECTION("existing rule") {
        rules.lookup = S_OK;
        error = MGEC__EXIST;
        releases = 1;
    }
    SECTION("lookup failed for another reason") { rules.lookup = E_ACCESSDENIED; }
    SECTION("rule activation failed") { mock.fail_rule = true; }
    SECTION("collection rejected the rule") {
        rules.add_result = E_ACCESSDENIED;
        releases = 1;
        adds = 1;
    }
    CHECK(fw.add_app_full_allowed("app.exe", "test").code() == error);
    CHECK(mock.rule_creations == adds);
    CHECK(rules.adds == adds);
    CHECK(rules.rule.releases == releases);
    CHECK(rules.releases == 1);
}

#endif
