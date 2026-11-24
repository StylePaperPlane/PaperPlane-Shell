# RpcInjection

## Architecture

- `shared/crypto` (`SharedCrypto`): independent static library for AES primitives.
- `shared/rpc` (`SharedRpc`): transport configuration, RPC client configuration, configuration hand-off, the MIDL contract, and the asynchronous command protocol.
- `RpcClient`: compiles the generated client stub (`message_c.c`) directly into the injected DLL.
- `RpcServerCoreLib`: compiles the generated server stub (`message_s.c`) into the reusable Core static library.
- `RpcClient`: injected RPC agent. It reads connection settings from the injector and owns the privileged persistent shell, asynchronous output pump, ACK replay, and input queue.
- `shared/control`: the single definition of the public control and event contracts; Core-local copies have been removed.
- `shared/ipc` (`ServerIpc`): Named Pipe client/server adapters, framing, and event delivery. Included in the solution for all configurations.
- `RpcServerCore`: `Core.exe` composition root containing process options, console lifetime, and the local IPC server adapter.
- `RpcServer`: `Host.exe` console frontend; connects through `ServerIpc` without linking the Core implementation.
- `Crypto`: loader/elevation entry point, API resolution, and process injection.
- `third_party/uac`: UAC reference implementation and AppInfo RPC stubs.
- `decrypt`: diagnostic/decryption utilities.

## Usage

Connection settings are required command-line arguments. No server address or
port is compiled into the binaries.

Start Core, then Host in another terminal:

```text
Core.exe --endpoint 8888
Host.exe
```

Both processes default to the local pipe `RpcInjection.Core.v1`; use the same
`--pipe <name>` on both for a separate instance. Exiting Host leaves Core and its
connections, sessions, and tasks running. Future WinUI frontends can use the same
IPC client and public contracts. The existing remote RPC protocol is unchanged.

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

## Wire encryption

Every RPC request and response is wrapped in an AES-128-CBC envelope and
authenticated with HMAC-SHA256 before it reaches the RPC stub. The protocol
version, nonce, ciphertext, and MAC are all mandatory. Plaintext messages,
envelopes without a MAC, and envelopes with an invalid MAC are rejected.

This application-layer channel is independent of Windows account trust, so it
works across machines that are not in the same domain. Encryption failures
cause the request or response to fail; there is no plaintext fallback.

## Asynchronous shell

After injection, the client creates the persistent shell through the existing
privilege chain. Commands run as independent asynchronous tasks instead of
blocking on a completion marker inside `Execute()`.

The server console supports:

```text
list
cmd <client-id-or-session>
<command>
--timeout <seconds> <command>
status
cancel
send <task-id> <input text>
exit
```

The command prompt returns immediately after submission. Output is streamed in
batches, acknowledged by sequence number, and replayed if an acknowledgement is
lost. The task remains alive across client reauthentication, supports explicit
timeouts and cancellation, and accepts additional stdin text through `send`.
The shell process is restarted through the unchanged privilege entry point
after cancellation or timeout.

The focused client reports its persistent `cmd.exe` working directory as part
of the session snapshot. It uses a private, synchronized probe outside command
stdout, so batched, partial, unterminated, or prompt-looking output cannot be
mistaken for a directory change. The Host redraws the prompt from saved session
state in light cyan; `路径未知>` is shown until the execution layer confirms a
directory. Shell instance generations prevent a late report from a previous
process from overwriting the current session.

The focused regression can be built without running it:

```powershell
.\tools\BuildAsyncCommandRegression.ps1
```

Add `-Run` to execute the ACK replay, input idempotence, and registry sequencing
checks.

## Build

Open `RpcInjection.sln` and build the desired x64 or x86 solution configuration
(x86 maps to Win32 projects).
Project references keep the shared libraries ahead of their consumers.

Generated outputs are separated by deployment role:

`Directory.Build.props` anchors output paths to this repository root, including
when a project is built directly. The x64 binary directories are:

- `artifacts/bin/x64/Debug/client/` and `artifacts/bin/x64/Release/client/`: `Crypto.exe`, `RpcClient.dll`.
- `artifacts/bin/x64/Debug/server/` and `artifacts/bin/x64/Release/server/`: `Host.exe`, `Core.exe`.

```text
artifacts/bin/<platform>/<configuration>/client/
    Crypto.exe
    RpcClient.dll

artifacts/bin/<platform>/<configuration>/server/
    Host.exe
    Core.exe

artifacts/lib/<platform>/<configuration>/shared/
    SharedCrypto.lib
    SharedRpc.lib
    ServerIpc.lib

artifacts/lib/<platform>/<configuration>/server/
    RpcServerCoreLib.lib
```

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
