#include <catch2/catch_test_macros.hpp>

#if defined(_WIN32)

// service.h uses the wide-character Win32 service APIs and LPCTSTR strings, so
// the simulated SCM test must compile against the Unicode Windows headers.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <DbgHelp.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <future>
#include <mutex>
#include <stdexcept>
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

#include <mmutilspp/util/os/win/service.h>

namespace {

using mmupp::util::os::win::service;

struct scm_mock
{
    std::mutex mtx;
    std::condition_variable cv;
    std::vector<DWORD> states;
    std::vector<DWORD> exit_codes;
    LPHANDLER_FUNCTION_EX handler = nullptr;
    LPVOID context = nullptr;
    std::atomic<ULONGLONG> tick{ 0 };

    void reset()
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            states.clear();
            exit_codes.clear();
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
    return TRUE;
}

BOOL WINAPI mmupp_test_StartServiceCtrlDispatcherW(const SERVICE_TABLE_ENTRYW* _table)
{
    if (_table && _table[0].lpServiceProc)
        _table[0].lpServiceProc(0, nullptr);
    return TRUE;
}

HANDLE WINAPI mmupp_test_RegisterEventSourceW(LPCWSTR, LPCWSTR)
{
    return reinterpret_cast<HANDLE>(static_cast<uintptr_t>(1));
}

BOOL WINAPI mmupp_test_DeregisterEventSource(HANDLE)
{
    return TRUE;
}

BOOL WINAPI mmupp_test_ReportEventW(
    HANDLE, WORD, WORD, DWORD, PSID, WORD, DWORD, LPCWSTR*, LPVOID)
{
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

#endif // _WIN32
