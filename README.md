# RpcInjection

项目已经按职责拆成 4 层：

- `shared/crypto`：AES 与传输加密公共实现，客户端和服务端统一复用。
- `shared/rpc`：RPC 协议头、MIDL 生成桩、传输配置与消息封装。
- `RpcClient`：注入后的 RPC agent，按 `include/` + `src/` 划分，shell 管理与 RPC 轮询解耦。
- `RpcServer`：控制台、客户端注册表、RPC 分发、主入口分离。
- `Crypto`：注入器工具，拆成 API 解析层、注入层和最小入口。

构建产物建议始终留在 VS 默认输出目录，不再把生成文件当作源码结构的一部分维护。
