# RpcInjection

## Architecture

- `shared/crypto` (`SharedCrypto`): independent static library for AES primitives.
- `shared/rpc` (`SharedRpc`): transport configuration, RPC client configuration, configuration hand-off, and the MIDL contract definition.
- `RpcClient`: compiles the generated client stub (`message_c.c`) directly into the injected DLL.
- `RpcServer`: compiles the generated server stub (`message_s.c`) directly into the server executable.
- `RpcClient`: injected RPC agent. It reads connection settings from the injector and owns shell/session behavior.
- `RpcServer`: RPC listener, request router, client registry, and console UI.
- `Crypto`: loader/elevation entry point, API resolution, and process injection.
- `third_party/uac`: UAC reference implementation and AppInfo RPC stubs.
- `decrypt`: diagnostic/decryption utilities.

## Usage

Connection settings are required command-line arguments. No server address or
port is compiled into the binaries.

Start the server:

```text
RpcServer.exe --endpoint 8888
```

Inject the client:

```text
Crypto.exe --server 127.0.0.1 --endpoint 8888
```

`Crypto.exe` attempts silent UAC elevation by default. Use `--no-elevate` to
inject with the current token. The elevated hand-off preserves the original
`--server`, `--endpoint`, and elevation options.

The injector passes connection settings to the injected DLL through a
per-target named shared mapping. The client DLL then creates the RPC binding;
there is no second copy of the connection constants in `RpcClient`.

## Build

Open `RpcInjection.sln` and build the desired x64 or Win32 configuration.
Project references keep the shared libraries ahead of their consumers. Build
outputs remain under `artifacts/`.

`Release|x64` uses the custom LLVM toolchain at
`D:\LLVM\llvm-project-main\cmake-build-release`: `clang-cl`, `lld-link`,
`llvm-lib`, and `llvm-strip`. This configuration enables O3, disables debug
information and incremental linking, enables link-time section folding, and
applies the CFG and cold/hot splitting passes supported by that LLVM build.
Final executables and DLLs are stripped after linking. Override the toolchain
root when needed by setting the `LLVMObfuscationRoot` MSBuild property.

The MIDL client and server stubs must never be compiled into the same binary.
They define the same global format-table names; each consumer builds only the
stub for its side of the RPC interface.
