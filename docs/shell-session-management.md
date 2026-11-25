# Shell 会话管理与 Ctrl+C

客户端负责确认 Shell 会话状态，Host 负责本地输入和客户端选择。Ctrl+C 是一次可重复的输入意图；会话拥有者根据当前状态决定向前台任务发出中断，还是退出当前子 Shell。

## 用户行为

| 当前状态 | Ctrl+C 行为 | 确认信号 |
| --- | --- | --- |
| 默认 cmd 中执行任务 | 向 ConPTY 写入单字节 `0x03` | 默认 cmd 的提示符握手 |
| 子 Shell 中执行任务 | 向 ConPTY 写入单字节 `0x03`，保留会话栈 | 当前子 Shell 的提示符握手 |
| 子 Shell 空闲 | 发送 `exit` | 上层 Shell 的提示符握手 |
| 默认 cmd 空闲，任务已完成 | Host 取消当前客户端选择 | 显示 `RPC-Async-Client >` |
| 已在客户端选择界面 | 清空当前输入，继续输入循环 | 再次显示客户端选择提示符 |
| 正在启动 Shell | 向启动中的前台任务发送一次中断 | 子级或上级提示符握手 |
| 正在退出或等待中断确认 | 忽略重复中断 | 等待当前迁移确认，防止误退上层 |

底层 cmd 由 `PersistentCmd` 持有，返回客户端选择界面时保留。显式 `cancel` 结束当前异步任务和它的 ConPTY Shell 栈，下次提交会启动新的底层 cmd。Ctrl+C 保留正在使用的会话。

## 分层与 Interface

```mermaid
flowchart TD
    Key[Windows 输入或 Ctrl+C] --> Input[ConsoleInput]
    Input --> Host[ConsoleHost 主循环]
    Host --> Transport[ServerControl 与输入序号]
    Transport --> Task[CommandTask 输入去重]
    Task --> Runner[ShellCommandRunner]
    Runner --> Manager[ShellSessionManager]
    Manager --> Dialect[ShellDialect]
    Runner --> Channel[ShellProcessSession 与 ConPTY]
    Channel --> Runner
```

`ConsoleInput` 是本地输入 Module，Interface 为 `ReadLine` 返回的 `Line / Interrupt / End`。它拥有控制台模式、基础行编辑和控制处理函数。Windows 回调只设置进程生命周期内的事件，并对 Ctrl+C 返回 `TRUE`；主循环处理 IPC。原生控制台直接读取键盘记录，重定向输入显式区分 `0x03` 和真正的 EOF。不会再把 CRT 的 Ctrl+C 后置错误或 EOF 当作退出应用。

`ConsoleHost` 只管理客户端选择和任务路由。当前有任务时，经已有的 `SendInput` 发送共享的 `kAsyncCommandInterruptInput`；没有任务时退回客户端选择。它不识别 cmd、powershell 或 pwsh，也不观察远端 `>` 或维护 Shell 层数。原有 `CancelCommand` 的粘性取消标志不用于表示反复的按键中断。

`CommandRegistry` 按任务保留有容量限制的输入队列。心跳在确认接收前重发队首。客户端按输入序号去重，并报告已接收序号、已应用序号和空闲提示符编号。服务端保存按键发出时确认的空闲提示符编号。若还有普通输入尚未应用，按键只会中断前台任务。

`ShellSessionManager` 管理客户端的 Shell 栈。它接受初始命令、按序输入和原始输出，将会话状态转成平台无关的写入操作。默认 cmd 的深度为 0。每次确认空闲提示符时更新编号，空闲退出只作用于对应编号。生产运行器和原生回归使用同一个接口。

`ShellDialect` 是内部 Adapter，负责直接交互启动的识别、父 Shell 引号规则和子 Shell 的提示符初始化。cmd 的 `$P/$G/$_` 与 PowerShell 的函数及单引号转义集中在这里。新增方言不需要让 Host 知道其语法。

`ShellCommandRunner` 拥有轮询、超时、输出解码、输入写入和任务完成标记。它先消费已到达的提示符，再解释下一条输入。子 Shell 保持当前异步任务运行；只有默认 cmd 返回后才执行任务完成握手。会话 Module 在这次任务结束时销毁，长期存在的默认 cmd 仍由 `ShellProcessSession` 和 `PersistentCmd` 管理。

`ShellProcessSession` 和 `PrivilegedShellProcess` 保留现有物理进程与管道所有权。ConPTY 启动设置 `STARTF_USESTDHANDLES`，标准句柄保持空值，使 Windows 从该 ConPTY 初始化句柄，避免继承 Host 的重定向输入输出。

## 会话状态与确认

每个栈帧保存 Shell 方言、独立提示符标记和阶段。`Ready` 接受 Shell 命令；普通命令转为 `Running`，直接交互启动建立 `Starting` 帧。只有执行产生的对应提示符才把帧置为 `Ready`。启动失败或原生 `exit` 产生祖先提示符时，栈收敛到该祖先，避免仅根据输入命令累加层数。

`Running` 和 `Starting` 收到前台中断后转为 `Interrupting`，输出原始中断动作。空闲子 Shell 只接受匹配其提示符编号的退出操作，随后转为 `Leaving`。晚到的前台中断和指向旧提示符的退出会被忽略。前台程序运行期间的普通 stdin 直接交给该程序。

提示符标记来自本进程的随机根标记和会话序号。初始化命令使用 `$G` 或 `[char]62` 在执行时拼接最后一个字符，完整标记不会出现在输入回显中。控制标记从新行开始；子 Shell 的可读路径提示符另起一行，避免长目录使 ConPTY 在标记内部换行。跨读取分包的标记前缀保留到下一次 `Consume`，其余输出立即交给解码器。

受管 PowerShell 启动时移除 PSReadLine，因为输入已经由 Host 按行编辑；远端编辑器的光标重绘会破坏流式提示符握手。由此，受管 Shell 不提供远端 PSReadLine 的历史与补全功能。

## 支持范围

受管的交互进入形式是直接执行 `cmd`、`powershell`、`pwsh`，支持带引号的完整可执行文件路径和 PowerShell 的 `& '路径'`。cmd 支持 `/q /d /a /u /e:on /e:off /f:on /f:off /v:on /v:off` 及 `/k [启动命令]`。PowerShell 支持 `-NoLogo -NoProfile -NoExit -Sta -Mta`。执行命令前，受管 cmd 会暂时换回普通提示符，避免后代 cmd 继承内部标记。

`cmd /c`、PowerShell 的 `-Command / -File / -EncodedCommand` 等脚本执行形式保持前台任务语义。用别名、脚本或含多个命令的外层表达式间接进入 Shell 时，客户端按前台任务处理。需要中断忽略 Ctrl+C 的前台程序时，可以显式取消任务。

## 构建和验证

工程文件已接入这些 Module：`RpcClient.vcxproj` 编译 `shell_session_manager.cpp` 和 `shell_dialect.cpp`；`RpcConsoleServer.vcxproj` 编译 `console_input.cpp`。Host 的启动调用为 `host.Run(input)`，输入 Module 由 `main` 创建并保持到运行结束。

客户端和 Core 需一同升级到 `async-command-v2`。客户端心跳使用 `CommandTask::ShellDirectory()` 取得包含任务进度的快照，并交给 `EncodeHeartbeatRequest`。Host 与 Core 间仍使用现有 `SendInput` 和 `CancelCommand` 调用。

独立回归入口：

```powershell
.\tools\BuildShellSessionRegression.ps1 -Run
```

该入口使用 MSVC C++20 和 `/W4 /WX`，编译生产会话 Module、方言 Adapter、本地输入 Module、命令解析器及任务登记表。测试覆盖混合嵌套、连续独立中断、迁移合并、前台 stdin、原生退出、启动失败、普通输出伪提示符、分包标记、父方言引号、重定向输入及 EOF。原生测试在隐藏的独立控制台产生真实 Ctrl+C，并通过当前用户的 ConPTY 执行 cmd、Windows PowerShell 和已安装的 pwsh。ConPTY 尺寸与生产配置相同，为 120×32，提示符使用生产生成的长度。

完整工程中的 `BuildAsyncCommandRegression.ps1 -Run` 用于验证异步协议、任务输入、命令登记和 Host 路由。独立 Shell 回归覆盖生产会话 Module、方言 Adapter、本地输入 Module 和真实 ConPTY；两者都不代替注入客户端后的完整端到端运行验证。

Windows 行为参考：[控制处理函数注册](https://learn.microsoft.com/en-us/windows/console/setconsolectrlhandler)、[控制台输入模式](https://learn.microsoft.com/en-us/windows/console/setconsolemode)、[伪控制台](https://learn.microsoft.com/en-us/windows/console/pseudoconsoles)、[Windows Terminal 关于重定向标准句柄的说明](https://github.com/microsoft/terminal/discussions/15814)。
