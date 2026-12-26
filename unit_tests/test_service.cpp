#include <catch2/catch_test_macros.hpp>

#if defined(_WIN32)

// The wrapper uses explicit W APIs and must also compile without UNICODE.
#include <windows.h>
#include <DbgHelp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

//-----------------------------------------------------------------------------
// Simulated SCM: rename the Win32 service APIs used by service.h and provide
// mock implementations below.  Windows headers are already included under
// their real names, so only the calls made inside service.h are redirected.
//-----------------------------------------------------------------------------
SERVICE_STATUS_HANDLE WINAPI mmupp_test_RegisterServiceCtrlHandlerExW(
    LPCWSTR, LPHANDLER_FUNCTION_EX, LPVOID);
BOOL WINAPI mmupp_test_SetServiceStatus(SERVICE_STATUS_HANDLE, LPSERVICE_STATUS);
BOOL WINAPI mmupp_test_StartServiceCtrlDispatcherW(const SERVICE_TABLE_ENTRYW*);
HANDLE WINAPI mmupp_test_RegisterEventSourceW(LPCWSTR, LPCWSTR);
BOOL WINAPI mmupp_test_DeregisterEventSource(HANDLE);
BOOL WINAPI mmupp_test_ReportEventW(
    HANDLE, WORD, WORD, DWORD, PSID, WORD, DWORD, LPCWSTR*, LPVOID);
ULONGLONG WINAPI mmupp_test_GetTickCount64();
VOID WINAPI mmupp_test_Sleep(DWORD);

#define RegisterServiceCtrlHandlerExW mmupp_test_RegisterServiceCtrlHandlerExW
#define SetServiceStatus mmupp_test_SetServiceStatus
#define StartServiceCtrlDispatcherW mmupp_test_StartServiceCtrlDispatcherW
#define RegisterEventSourceW mmupp_test_RegisterEventSourceW
#define DeregisterEventSource mmupp_test_DeregisterEventSource
#define ReportEventW mmupp_test_ReportEventW
#define GetTickCount64 mmupp_test_GetTickCount64
#define Sleep mmupp_test_Sleep
#define SetUnhandledExceptionFilter(filter) ((void)0)

#include <mmutilspp/util/os/win/service.h>
#undef SetUnhandledExceptionFilter

namespace {

using mmupp::util::os::win::service;

// Registration, reporting and cleanup are synchronous on the calling thread.
// Keep unrelated events from background service callbacks out of the capture.
struct event_log_mock
{
    bool fail_registration = false;
    bool fail_report = false;
    std::wstring source;
    std::vector<std::wstring> strings;
    DWORD id = 0;
    WORD type = 0;
    int deregistrations = 0;
};
thread_local event_log_mock event_log;

struct scm_mock
{
    std::mutex mtx;
    std::condition_variable cv;
    std::vector<DWORD> states;
    std::vector<DWORD> exit_codes;
    std::vector<DWORD> failed_states;
    LPHANDLER_FUNCTION_EX handler = nullptr;
    LPVOID context = nullptr;
    std::atomic<ULONGLONG> tick{ 0 };

    void reset()
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            states.clear();
            exit_codes.clear();
            failed_states.clear();
            handler = nullptr;
            context = nullptr;
        }
        tick.store(0, std::memory_order_release);
    }

    void record(DWORD _state, DWORD _exit_code)
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            states.push_back(_state);
            exit_codes.push_back(_exit_code);
        }
        cv.notify_all();
    }

    bool wait_for(DWORD _state, int _timeout_ms = 5000)
    {
        std::unique_lock<std::mutex> lock(mtx);
        return cv.wait_for(lock, std::chrono::milliseconds(_timeout_ms), [&] {
            return std::find(states.begin(), states.end(), _state) != states.end();
        });
    }

    DWORD invoke_ctrl(DWORD _ctrl)
    {
        LPHANDLER_FUNCTION_EX h = nullptr;
        LPVOID ctx = nullptr;
        {
            std::lock_guard<std::mutex> lock(mtx);
            h = handler;
            ctx = context;
        }
        if (!h)
            return ERROR_CALL_NOT_IMPLEMENTED;
        return h(_ctrl, 0, nullptr, ctx);
    }

    std::vector<DWORD> state_list()
    {
        std::lock_guard<std::mutex> lock(mtx);
        return states;
    }

    std::vector<DWORD> exit_code_list()
    {
        std::lock_guard<std::mutex> lock(mtx);
        return exit_codes;
    }
};

scm_mock& scm()
{
    static scm_mock instance;
    return instance;
}

bool has_state(const std::vector<DWORD>& _states, DWORD _state)
{
    return std::find(_states.begin(), _states.end(), _state) != _states.end();
}

size_t count_state(const std::vector<DWORD>& _states, DWORD _state)
{
    return static_cast<size_t>(std::count(_states.begin(), _states.end(), _state));
}

bool wait_until(const std::atomic<bool>& _flag, int _timeout_ms = 3000)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(_timeout_ms);
    while (!_flag.load(std::memory_order_acquire)) {
        if (std::chrono::steady_clock::now() > deadline)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

struct service_env
{
    service& svc;

    service_env()
        : svc(service::instance())
    {
        clear_callbacks();
        svc.set_service_name("mmupp_test_service");
        scm().reset();
        event_log = {};
    }

    ~service_env()
    {
        clear_callbacks();
    }

    void clear_callbacks()
    {
        svc.on_init({});
        svc.on_start_req({});
        svc.on_stop_req({});
        svc.on_start_pending({});
        svc.on_stop_pending({});
        svc.on_loop({});
        svc.on_exit({});
        svc.on_started({});
        svc.on_stopped({});
        svc.on_log({});
    }
};

} // namespace

//-----------------------------------------------------------------------------
// Mock implementations
//-----------------------------------------------------------------------------
SERVICE_STATUS_HANDLE WINAPI mmupp_test_RegisterServiceCtrlHandlerExW(
    LPCWSTR, LPHANDLER_FUNCTION_EX _handler, LPVOID _context)
{
    auto& m = scm();
    {
        std::lock_guard<std::mutex> lock(m.mtx);
        m.handler = _handler;
        m.context = _context;
    }
    m.cv.notify_all();
    return reinterpret_cast<SERVICE_STATUS_HANDLE>(static_cast<uintptr_t>(0x1234));
}

BOOL WINAPI mmupp_test_SetServiceStatus(SERVICE_STATUS_HANDLE, LPSERVICE_STATUS _status)
{
    scm().record(_status->dwCurrentState, _status->dwWin32ExitCode);
    if (has_state(scm().failed_states, _status->dwCurrentState)) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

BOOL WINAPI mmupp_test_StartServiceCtrlDispatcherW(const SERVICE_TABLE_ENTRYW* _table)
{
    if (_table && _table[0].lpServiceProc)
        _table[0].lpServiceProc(0, nullptr);
    return TRUE;
}

HANDLE WINAPI mmupp_test_RegisterEventSourceW(LPCWSTR, LPCWSTR source)
{
    if (event_log.fail_registration) {
        SetLastError(ERROR_ACCESS_DENIED);
        return nullptr;
    }
    event_log.source = source;
    return &event_log;
}

BOOL WINAPI mmupp_test_DeregisterEventSource(HANDLE handle)
{
    if (handle != &event_log)
        return FALSE;
    ++event_log.deregistrations;
    return TRUE;
}

BOOL WINAPI mmupp_test_ReportEventW(
    HANDLE handle, WORD type, WORD, DWORD id, PSID, WORD count, DWORD, LPCWSTR* strings, LPVOID)
{
    if (handle != &event_log || event_log.fail_report) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (count != 2 || !strings || !strings[0] || !strings[1]) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    event_log.type = type;
    event_log.id = id;
    event_log.strings.assign(strings, strings + count);
    return TRUE;
}

ULONGLONG WINAPI mmupp_test_GetTickCount64()
{
    return scm().tick.load(std::memory_order_acquire);
}

VOID WINAPI mmupp_test_Sleep(DWORD _ms)
{
    scm().tick.fetch_add(_ms, std::memory_order_acq_rel);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

//-----------------------------------------------------------------------------
// Tests
//-----------------------------------------------------------------------------

TEST_CASE("service run returns the first failed status report and resets it on retry", "[service]") {
    service_env env;
    env.svc.on_loop([] {
        if (!scm().wait_for(SERVICE_RUNNING) || scm().invoke_ctrl(SERVICE_CONTROL_STOP) != NO_ERROR)
            return mgpp::err{ MGEC__ERR, "mock service could not stop" };
        return mgpp::err{};
    });

    const struct { std::vector<DWORD> failures; const char* first; } cases[] = {
        { { SERVICE_START_PENDING, SERVICE_RUNNING, SERVICE_STOPPED }, "SERVICE_START_PENDING" },
        { { SERVICE_RUNNING }, "SERVICE_RUNNING" },
        { { SERVICE_STOP_PENDING }, "SERVICE_STOP_PENDING" },
        { { SERVICE_STOPPED }, "SERVICE_STOPPED" },
    };
    for (const auto& entry : cases) {
        CAPTURE(entry.first);
        scm().failed_states = entry.failures;
        const auto result = env.svc.run();
        REQUIRE(result.code() == MGEC__PERM);
        CHECK(std::string(result.message().c_str()).find(entry.first) != std::string::npos);
        CHECK(count_state(scm().state_list(), SERVICE_STOPPED) == 1);
        scm().reset();
    }
    CHECK(env.svc.run().ok());
}

TEST_CASE("service reports the wide event source, message and severity", "[service]") {
    service_env env;
    env.svc.set_service_name(u8"测试服务");
    using level = service::event_level_e;
    const struct { level value; WORD type; } cases[] = {
        { level::info, EVENTLOG_INFORMATION_TYPE },
        { level::warn, EVENTLOG_WARNING_TYPE },
        { level::error, EVENTLOG_ERROR_TYPE },
    };
    for (const auto& entry : cases) {
        event_log = {};
        REQUIRE(env.svc.report_event(entry.value, u8"事件消息").ok());
        CHECK(event_log.source == L"测试服务");
        REQUIRE(event_log.strings.size() == 2);
        CHECK(event_log.strings[0] == L"测试服务");
        CHECK(event_log.strings[1] == L"事件消息");
        CHECK(event_log.type == entry.type);
        CHECK(event_log.id == static_cast<DWORD>(entry.value));
        CHECK(event_log.deregistrations == 1);
    }
}

TEST_CASE("service propagates event log errors and closes only acquired sources", "[service]") {
    service_env env;
    using level = service::event_level_e;
    SECTION("registration failed") {
        event_log.fail_registration = true;
        CHECK(env.svc.report_event(level::error, "test").code() == MGEC__PERM);
        CHECK(event_log.deregistrations == 0);
    }
    SECTION("report failed") {
        event_log.fail_report = true;
        CHECK(env.svc.report_event(level::error, "test").code() == MGEC__BADF);
        CHECK(event_log.deregistrations == 1);
    }
}

TEST_CASE("service reports RUNNING without start callbacks", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<bool> stop_flag{ false };
    std::atomic<int> loop_entered{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<int> stopped_count{ 0 };

    svc.on_loop([&] {
        loop_entered.fetch_add(1);
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });

    REQUIRE(scm().wait_for(SERVICE_RUNNING));

    {
        auto states = scm().state_list();
        CHECK(std::count(states.begin(), states.end(), SERVICE_RUNNING) == 1);
        CHECK(states.back() == SERVICE_RUNNING);
    }

    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    CHECK_FALSE(static_cast<bool>(run_result));
    CHECK(loop_entered.load() == 1);
    CHECK(stop_req_count.load() == 1);
    CHECK(stopped_count.load() == 1);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() == NO_ERROR);
    auto running_it = std::find(states.begin(), states.end(), SERVICE_RUNNING);
    auto stopped_it = std::find(states.begin(), states.end(), SERVICE_STOPPED);
    REQUIRE(running_it != states.end());
    REQUIRE(stopped_it != states.end());
    CHECK(running_it < stopped_it);
}

TEST_CASE("service reports RUNNING after start callbacks and STOPPED on stop", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<int> pending_count{ 0 };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stopped_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress& _progress) {
        pending_count.fetch_add(1);
        _progress.set_rate(50);
        return mgpp::err{};
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });

    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    {
        auto states = scm().state_list();
        CHECK(std::count(states.begin(), states.end(), SERVICE_RUNNING) == 1);
        CHECK(states.back() == SERVICE_RUNNING);
    }

    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    CHECK_FALSE(static_cast<bool>(run_result));
    CHECK(pending_count.load() == 1);
    CHECK(started_count.load() == 1);
    CHECK(stopped_count.load() == 1);
    CHECK(stop_req_count.load() == 1);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() == NO_ERROR);
    auto running_it = std::find(states.begin(), states.end(), SERVICE_RUNNING);
    auto stopped_it = std::find(states.begin(), states.end(), SERVICE_STOPPED);
    REQUIRE(running_it != states.end());
    REQUIRE(stopped_it != states.end());
    CHECK(running_it < stopped_it);
}

TEST_CASE("service start_pending error suppresses RUNNING and fails run", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<int> pending_count{ 0 };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<int> loop_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress&) {
        pending_count.fetch_add(1);
        return mgpp::err{ MGEC__ERR, "start failed" };
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        loop_count.fetch_add(1);
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    const bool finished = wait_until(run_done);
    if (!finished)
        stop_flag.store(true, std::memory_order_release);
    runner.join();
    REQUIRE(finished);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(pending_count.load() == 1);
    CHECK(started_count.load() == 0);
    CHECK(stop_req_count.load() == 1);
    CHECK(loop_count.load() == 1);
}

TEST_CASE("service start_pending exception suppresses RUNNING and fails run", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<int> started_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress&) -> mgpp::err {
        throw std::runtime_error("start boom");
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    const bool finished = wait_until(run_done);
    if (!finished)
        stop_flag.store(true, std::memory_order_release);
    runner.join();
    REQUIRE(finished);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(started_count.load() == 0);
    CHECK(stop_req_count.load() == 1);
}

TEST_CASE("service started callback error suppresses RUNNING and fails run", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<int> pending_count{ 0 };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress&) {
        pending_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{ MGEC__ERR, "started failed" };
    });
    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    const bool finished = wait_until(run_done);
    if (!finished)
        stop_flag.store(true, std::memory_order_release);
    runner.join();
    REQUIRE(finished);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(pending_count.load() == 1);
    CHECK(started_count.load() == 1);
    CHECK(stop_req_count.load() == 1);
}

TEST_CASE("service start_pending timeout suppresses RUNNING and fails run", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::promise<void> gate;
    auto gate_future = gate.get_future().share();
    std::atomic<bool> pending_returned{ false };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress&) {
        gate_future.wait();
        pending_returned.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    const bool finished = wait_until(run_done);
    if (!finished)
        stop_flag.store(true, std::memory_order_release);
    runner.join();
    REQUIRE(finished);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(run_result.code() == MGEC__TIMEDOUT);
    CHECK(started_count.load() == 0);
    CHECK(stop_req_count.load() == 1);

    // Release the abandoned pending callback: it must not publish RUNNING or
    // run the started callback afterwards.
    gate.set_value();
    for (int i = 0; i < 2000 && !pending_returned.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(pending_returned.load());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto states_after = scm().state_list();
    CHECK_FALSE(has_state(states_after, SERVICE_RUNNING));
    CHECK(states_after.size() == states.size());
    CHECK(started_count.load() == 0);
}

TEST_CASE("service main loop exiting early keeps STOPPED final and blocks late RUNNING", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::promise<void> gate;
    auto gate_future = gate.get_future().share();
    std::atomic<bool> pending_returned{ false };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stopped_count{ 0 };

    svc.on_start_pending([&](service::pending_progress&) {
        gate_future.wait();
        pending_returned.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        return mgpp::err{}; // exits immediately while start phase still pending
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        return mgpp::err{};
    });

    mgpp::err run_result = svc.run();

    auto states = scm().state_list();
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    CHECK(stopped_count.load() == 1);

    // Releasing the slow pending callback must not publish anything new.
    gate.set_value();
    for (int i = 0; i < 2000 && !pending_returned.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(pending_returned.load());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto states_after = scm().state_list();
    CHECK_FALSE(has_state(states_after, SERVICE_RUNNING));
    CHECK(states_after.size() == states.size());
    CHECK(started_count.load() == 0);
}

TEST_CASE("service stop request while start is pending blocks late RUNNING", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::promise<void> gate;
    auto gate_future = gate.get_future().share();
    std::atomic<bool> pending_returned{ false };
    std::atomic<int> started_count{ 0 };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<bool> stop_flag{ false };

    svc.on_start_pending([&](service::pending_progress&) {
        gate_future.wait();
        pending_returned.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_started([&] {
        started_count.fetch_add(1);
        return mgpp::err{};
    });
    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) {
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });

    REQUIRE(scm().wait_for(SERVICE_START_PENDING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    auto states = scm().state_list();
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK_FALSE(has_state(states, SERVICE_RUNNING));
    CHECK(started_count.load() == 0);
    CHECK(stop_req_count.load() == 1);

    gate.set_value();
    for (int i = 0; i < 2000 && !pending_returned.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(pending_returned.load());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));

    auto states_after = scm().state_list();
    CHECK_FALSE(has_state(states_after, SERVICE_RUNNING));
    CHECK(states_after.size() == states.size());
    CHECK(started_count.load() == 0);
    CHECK_FALSE(static_cast<bool>(run_result));
}

TEST_CASE("stop phase runs stop_req then stop_pending then stopped and reports STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<bool> stop_flag{ false };
    std::atomic<bool> pending_finished{ false };
    std::atomic<bool> pending_before_stopped{ false };
    std::mutex order_mtx;
    std::vector<int> order;
    auto record = [&](int _id) {
        std::lock_guard<std::mutex> lock(order_mtx);
        order.push_back(_id);
    };

    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        record(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) {
        record(2);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        pending_finished.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stopped([&] {
        record(3);
        pending_before_stopped.store(pending_finished.load(std::memory_order_acquire));
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() == NO_ERROR);
    CHECK_FALSE(static_cast<bool>(run_result));
    CHECK(pending_before_stopped.load());
    REQUIRE(order.size() == 3);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
    CHECK(order[2] == 3);
}

TEST_CASE("stop_pending error fails run and reports STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<bool> stop_flag{ false };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<int> pending_count{ 0 };
    std::atomic<int> stopped_count{ 0 };
    std::mutex order_mtx;
    std::vector<int> order;
    auto record = [&](int _id) {
        std::lock_guard<std::mutex> lock(order_mtx);
        order.push_back(_id);
    };

    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        record(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) {
        pending_count.fetch_add(1);
        record(2);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return mgpp::err{ MGEC__ERR, "stop pending failed" };
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        record(3);
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(stop_req_count.load() == 1);
    CHECK(pending_count.load() == 1);
    CHECK(stopped_count.load() == 0);
    REQUIRE(order.size() == 2);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
}

TEST_CASE("stop_pending exception fails run and reports STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<bool> stop_flag{ false };
    std::atomic<int> pending_count{ 0 };
    std::atomic<int> stopped_count{ 0 };

    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) -> mgpp::err {
        pending_count.fetch_add(1);
        throw std::runtime_error("stop boom");
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    runner.join();

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(pending_count.load() == 1);
    CHECK(stopped_count.load() == 0);
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
}

TEST_CASE("stop_pending timeout fails run and reports STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::promise<void> gate;
    auto gate_future = gate.get_future().share();
    std::atomic<bool> stop_flag{ false };
    std::atomic<bool> pending_started{ false };
    std::atomic<bool> pending_returned{ false };
    std::atomic<int> pending_count{ 0 };

    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) {
        pending_count.fetch_add(1);
        pending_started.store(true, std::memory_order_release);
        gate_future.wait();
        pending_returned.store(true, std::memory_order_release);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    const bool finished = wait_until(run_done, 3000);
    if (!finished)
        stop_flag.store(true, std::memory_order_release);
    runner.join();
    REQUIRE(finished);
    REQUIRE(pending_started.load());

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(pending_count.load() == 1);
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
    CHECK(run_result.code() == MGEC__TIMEDOUT);

    gate.set_value();
    wait_until(pending_returned, 2000);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    auto states_after = scm().state_list();
    CHECK(count_state(states_after, SERVICE_STOPPED) == 1);
    CHECK(states_after.size() == states.size());
    CHECK(pending_returned.load());
}

TEST_CASE("repeated STOP requests share the stop task and publish STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::promise<void> gate;
    auto gate_future = gate.get_future().share();
    std::atomic<bool> gate_released{ false };
    auto release_gate = [&] {
        bool expected = false;
        if (gate_released.compare_exchange_strong(expected, true))
            gate.set_value();
    };
    std::atomic<bool> stop_flag{ false };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<int> pending_count{ 0 };
    std::atomic<bool> pending_started{ false };

    svc.on_loop([&] {
        while (!stop_flag.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        stop_flag.store(true, std::memory_order_release);
        return mgpp::err{};
    });
    svc.on_stop_pending([&](service::pending_progress&) {
        const int n = pending_count.fetch_add(1);
        if (n == 0) {
            pending_started.store(true, std::memory_order_release);
            gate_future.wait();
        }
        return mgpp::err{};
    });

    mgpp::err run_result;
    std::thread runner([&] { run_result = svc.run(); });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    REQUIRE(wait_until(pending_started, 2000));

    std::atomic<bool> second_done{ false };
    DWORD second_rc = 0;
    std::thread second([&] {
        second_rc = scm().invoke_ctrl(SERVICE_CONTROL_SHUTDOWN);
        second_done.store(true, std::memory_order_release);
    });
    const bool second_returned = wait_until(second_done, 500);
    if (!second_returned)
        release_gate();
    second.join();
    CHECK(second_returned);
    CHECK(second_rc == NO_ERROR);
    CHECK(stop_req_count.load() == 1);
    CHECK(pending_count.load() == 1);

    release_gate();
    runner.join();

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() == NO_ERROR);
    CHECK_FALSE(static_cast<bool>(run_result));
    CHECK(pending_count.load() == 1);

    const size_t state_count_before = states.size();
    CHECK(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    CHECK(scm().state_list().size() == state_count_before);
}

TEST_CASE("stop_req error fails run and reports STOPPED once", "[service]") {
    service_env env;
    auto& svc = env.svc;

    std::atomic<bool> loop_release{ false };
    std::atomic<int> stop_req_count{ 0 };
    std::atomic<int> stopped_count{ 0 };

    svc.on_loop([&] {
        while (!loop_release.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return mgpp::err{};
    });
    svc.on_stop_req([&] {
        stop_req_count.fetch_add(1);
        return mgpp::err{ MGEC__ERR, "stop_req failed" };
    });
    svc.on_stopped([&] {
        stopped_count.fetch_add(1);
        return mgpp::err{};
    });

    std::atomic<bool> run_done{ false };
    mgpp::err run_result;
    std::thread runner([&] {
        run_result = svc.run();
        run_done.store(true, std::memory_order_release);
    });
    REQUIRE(scm().wait_for(SERVICE_RUNNING));
    REQUIRE(scm().invoke_ctrl(SERVICE_CONTROL_STOP) == NO_ERROR);
    loop_release.store(true, std::memory_order_release);
    const bool finished = wait_until(run_done, 3000);
    runner.join();
    REQUIRE(finished);

    auto states = scm().state_list();
    auto exit_codes = scm().exit_code_list();
    CHECK(stop_req_count.load() == 1);
    CHECK(stopped_count.load() == 0);
    CHECK(count_state(states, SERVICE_STOPPED) == 1);
    REQUIRE(!states.empty());
    CHECK(states.back() == SERVICE_STOPPED);
    CHECK(exit_codes.back() != NO_ERROR);
    CHECK(static_cast<bool>(run_result));
}

#endif // _WIN32
