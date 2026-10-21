# RpcInjection

## Architecture

- `shared/crypto` (`SharedCrypto`): independent static library for AES primitives.
- `shared/rpc` (`SharedRpc`): independent static library for MIDL stubs, transport configuration, RPC client configuration, and configuration hand-off.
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
`SharedCrypto` and `SharedRpc` are built before their consumers through
Visual Studio project references. Build outputs remain under `artifacts/`.
