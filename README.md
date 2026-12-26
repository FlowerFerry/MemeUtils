# MemeUtils
一些 C++ 小工具

## mmutils
使用C语言实现的一些小工具库

- hardware : 获取硬件相关信息
- io : 一些IO操作
- sync : 同步相关

## mmutilspp
使用C++实现的一些小工具库

- numeric/value_range : 数值区间。整数运算溢出时饱和到边界，结果仍是包络，但会丢失越界数量级；需要知道是否被夹过、或除法答案是否可用时，改用 try_add / try_subtract / try_multiply / try_divide
- thrd/dispatcher : 固定线程数的任务分发器。submit 返回 void，底层队列拒绝该任务（如入队失败）时任务被静默丢弃且不计入待办；需要判断是否成功提交时用 try_submit（返回 bool，失败不计入待办，不会阻塞 wait_for_tasks 或析构）

## 运行测试

在仓库根目录使用 CMake 3.20 或更高版本和支持 C++17 的编译器。首次配置会通过 Git 获取测试依赖。

```sh
cmake -S unit_tests -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

CTest 运行一个 Catch2 测试程序。可用 `ctest --test-dir build -C Release -V` 查看用例和断言总数。要单独检查文件比较或网络模块，可给测试程序传入 `"[file_compare]"` 或 `"[net]"`。

Windows 进程互斥量测试需要对应的实现头文件。翻译测试需要 `translation.h` 和可编译的 MemeString `synchronized.h`。等 `load_from_mo_file` 实现后，可在配置时加上 `-DMEMEUTILS_TEST_MO_LOADER=ON` 启用 MO 文件加载测试。
