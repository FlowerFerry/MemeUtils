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
