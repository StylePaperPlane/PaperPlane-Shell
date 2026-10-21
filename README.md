# RpcInjection

项目已经按职责拆成 4 层：

- `shared/crypto`：AES 与传输加密公共实现，客户端和服务端统一复用。
- `shared/rpc`：RPC 协议头、MIDL 生成桩、传输配置与消息封装。
- `RpcClient`：注入后的 RPC agent，按 `include/` + `src/` 划分，shell 管理与 RPC 轮询解耦。
- `RpcServer`：控制台、客户端注册表、RPC 分发、主入口分离。
- `Crypto`：注入器工具，拆成 API 解析层、注入层和最小入口。
- `third_party/uac`：UAC 提权参考实现及 AppInfo RPC 生成桩。

构建产物建议始终留在 VS 默认输出目录，不再把生成文件当作源码结构的一部分维护。

## 提权与注入策略（Windows 11 修复后）

- **默认不提权**：`Crypto.exe` 直接用当前令牌注入（普通用户就是普通用户权限）。
- **显式自提权**：`Crypto.exe --elevate` 走 CMLuaUtil 静默自提权（`Crypto/src/uac.cpp`），成功后由高完整性实例接管注入；失败则打印提示并用当前令牌继续，**不弹 UAC、不 `runas` 重启**。
- 两条历史故障点已修：
  1. `CoGetObject` 原来只从 `combase.dll` 解析，而 Windows 11 25H2 的 combase 不导出它（独立版走 ole32 导入表所以正常）→ 方法 41 一直 `api_missing`。现在同时从 `ole32.dll` 解析。
  2. 提权调用必须排在 `InitializeApiTable()` **之后**，否则所有 `Api<>` 为空，策略/令牌类型全读默认值，入口提权必然失败。
- 自注入直接使用 `GetCurrentProcess()` 伪句柄，不经过 `OpenProcess`；跨进程注入的 `OpenProcess` 只申请 `PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE`。
- `RpcClient` agent 拿不到高权限令牌（或提权链路失败）时，回退到当前用户令牌创建 `cmd.exe`，不会弹 UAC，也不会因为拿不到 SYSTEM 令牌而让 agent 静默失效。
- 诊断日志：设置环境变量 `CRYPTO_DIAG=1`，日志写到 `%TEMP%\CryptoDiag.log`。注意：`--elevate` 拉起的子进程由 COM 服务器启动，不继承调用者环境变量，因此子进程不写该日志。
