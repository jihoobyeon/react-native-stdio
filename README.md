# react-native-stdio

A small React Native TurboModule for **spawning external processes and talking to them over stdin/stdout/stderr** on **macOS** and **Windows**.

It was built to run language servers (LSP) from a native-feeling desktop editor, but it is protocol-agnostic: it moves bytes, nothing more. Framing (e.g. LSP's `Content-Length`) and JSON-RPC live in your JS code.

## Features

- Start a process with `command`, `args`, `cwd`, `env`
- Write to stdin (ordered, resolves when the bytes are actually written), close stdin
- Receive stdout / stderr as raw bytes (base64-encoded across the bridge)
- Exit notification with exit code, delivered **after** all remaining output
- Graceful error codes (command not found, launch failed, ...)
- Cleanup of child processes on JS reload and app termination
- Windows: `.cmd`/`.bat` launchers (e.g. npm-installed servers), `PATHEXT` lookup, Job Object so grandchildren are cleaned up too
- macOS: `PATH` lookup that also covers common Homebrew locations (GUI apps don't inherit your shell's `PATH`)

## Platform support

| Platform | Status |
|---|---|
| macOS (React Native macOS) | Supported |
| Windows (React Native Windows) | Supported |
| iOS / Android / Linux | Not supported |

Requires the New Architecture (TurboModules + Codegen `EventEmitter`). Check that your React Native, React Native macOS, and React Native Windows versions support `CodegenTypes.EventEmitter`.

## Installation

```sh
npm install react-native-stdio
```

**macOS**

```sh
cd macos && pod install
```

**Windows**

```sh
npx react-native autolink-windows
```

Then rebuild the native app (a JS reload is not enough).

### macOS: disable App Sandbox

The module launches arbitrary executables, which the macOS **App Sandbox does not allow**. Make sure `com.apple.security.app-sandbox` is disabled in your app's entitlements. This means the app can't be distributed through the Mac App Store. Direct distribution (Hardened Runtime + notarization) works.

## API

The native module is registered under the name **`RNStdio`**.

```ts
import Stdio from 'react-native-stdio'; // adjust to your package's entry point
```

### Methods

| Method | Description |
|---|---|
| `startProcess(id, command, args, cwd, env): Promise<void>` | Starts a process. `id` is **chosen by the caller** (see below). |
| `writeStdin(id, bytes): Promise<void>` | Writes base64-encoded bytes to stdin. Calls are processed in order. |
| `closeStdin(id): Promise<void>` | Closes stdin after all previously queued writes. |
| `killProcess(id): Promise<void>` | Terminates the process. Resolves after the process has actually exited. |

Parameters:

- **`id: number`** is a unique integer you generate. Pick the id *before* calling `startProcess` and register your event handlers for it first, so output produced immediately after launch is never missed. Never reuse an id.
- **`command: string`** is an absolute path, a path relative to `cwd`, or a bare name resolved via `PATH`.
- **`args: string[]`**
- **`cwd: string`**: working directory. Empty string uses the app's default directory.
- **`env: string`**: a **JSON string** of `{ "KEY": "value" }`. It is **merged into the parent environment** (it does not replace it).
- **`bytes: string`**: base64-encoded.

### Events

| Event | Payload | Notes |
|---|---|---|
| `onStdout` | `{ id: number, bytes: string }` | base64 |
| `onStderr` | `{ id: number, bytes: string }` | base64. **Always consume it**, otherwise a chatty process can block on a full pipe. |
| `onExit` | `{ id: number, code: number }` | Sent after remaining stdout/stderr has been delivered. |
| `onError` | `{ id: number, message: string }` | Pipe/read errors. See platform notes. |

```ts
const sub = Stdio.onStdout(({ id, bytes }) => { /* ... */ });
sub.remove();
```

Subscribe **once** at module level and dispatch by `id`. Do not tie subscriptions to React component lifecycles.

### Error codes

`startProcess`, `writeStdin`, `closeStdin`, and `killProcess` reject with an error whose `code` is one of:

| Code | Meaning |
|---|---|
| `E_NOT_FOUND` | Executable could not be resolved. |
| `E_LAUNCH_FAILED` | The OS refused to start the process. `message` has details. |
| `E_DUPLICATE_ID` | `id` is already in use. |
| `E_NO_PROCESS` | No such process (or it already exited). |
| `E_STDIN_CLOSED` | `closeStdin` was already called. |
| `E_BAD_BASE64` | `bytes` is not valid base64. |
| `E_WRITE_FAILED` | Writing to stdin failed (e.g. the process died). |
| `E_UNSAFE_ARGS` | *(Windows)* an argument for a `.cmd`/`.bat` launch contains characters that `cmd.exe` would interpret (`" % & \| < > ^` or newlines). Rejected to prevent command injection. |

## Usage

A minimal wrapper that dispatches events by process id:

```ts
import Stdio from 'react-native-stdio';

type Handlers = {
  onStdout: (data: Uint8Array) => void;
  onStderr: (data: Uint8Array) => void;
  onExit: (code: number) => void;
  onError: (message: string) => void;
};

const handlers = new Map<number, Handlers>();
let nextId = 1;
let initialized = false;

function init() {
  if (initialized) return;
  initialized = true;
  Stdio.onStdout(({ id, bytes }) => handlers.get(id)?.onStdout(base64ToBytes(bytes)));
  Stdio.onStderr(({ id, bytes }) => handlers.get(id)?.onStderr(base64ToBytes(bytes)));
  Stdio.onExit(({ id, code }) => {
    handlers.get(id)?.onExit(code);
    handlers.delete(id);
  });
  Stdio.onError(({ id, message }) => handlers.get(id)?.onError(message));
}

export async function spawn(
  command: string,
  args: string[],
  cwd: string,
  env: Record<string, string>,
  h: Handlers,
): Promise<number> {
  init();
  const id = nextId++;
  handlers.set(id, h); // register BEFORE starting
  try {
    await Stdio.startProcess(id, command, args, cwd, JSON.stringify(env));
  } catch (e) {
    handlers.delete(id);
    throw e;
  }
  return id;
}
```

You need a `base64ToBytes` / `bytesToBase64` pair. A dependency-free implementation is a few lines of lookup-table code, or use a library such as `base64-js`.

### Talking LSP

Typical lifecycle for a language server:

1. `spawn(...)` the server with stdio transport.
2. Wrap `onStdout`/`writeStdin` in a message reader/writer (for example `ReadableStreamMessageReader` / `WriteableStreamMessageWriter` from `vscode-jsonrpc`, or your own `Content-Length` parser).
3. `initialize` → `initialized` → work.
4. Shut down: `shutdown` request → `exit` notification → `closeStdin(id)`.
5. If the process hasn't exited after a timeout, `killProcess(id)`.

Remember that `Content-Length` counts **bytes, not characters**. Parse headers from a byte buffer and decode the body only after you have exactly N bytes.

## Behavior and guarantees

- **Ordering:** `writeStdin` calls on the same process are executed in call order. `closeStdin` runs after all earlier writes.
- **Exit after output:** `onExit` is emitted only after stdout and stderr reached EOF, so the last lines of output are not lost. *(Windows: if a grandchild process keeps the pipe open, the module waits at most 2 seconds, then cuts the read.)*
- **Environment:** `env` is merged over the parent environment. On Windows, merging matters because servers often fail to start without `SystemRoot`/`PATH`.
- **Cleanup:** All running child processes are terminated when the module is invalidated (JS reload) or the app quits normally.
- **Launch failure:** If `startProcess` rejects, no `onExit` is emitted for that id.

## Platform notes

### macOS

- Uses `NSTask`. Graceful termination: `killProcess` sends `SIGTERM`, then `SIGKILL` after 3 seconds.
- Exit code is **negative (`-signal`)** if the process was terminated by a signal.
- The executable lookup searches `PATH` from `env` and the parent, plus `/opt/homebrew/bin`, `/usr/local/bin`, `/usr/bin`, `/bin`. Servers installed elsewhere need an absolute path.
- If the app is **force-quit or crashes**, child processes may be left running (`NSTask` has no parent-death guarantee).
- `onError` is currently not emitted on macOS; write errors surface through `writeStdin` rejections.

### Windows

- Uses `CreateProcessW` with anonymous pipes, `CREATE_NO_WINDOW`, and an inherit-only-these-handles list.
- Each process runs inside a **Job Object** with kill-on-close, so the whole process tree is terminated if the app dies and on `killProcess`.
- `killProcess` is a **forced termination** (Windows has no `SIGTERM` for console-less processes). Do the graceful shutdown (e.g. LSP `shutdown`/`exit`) in JS first.
- Executable lookup honors `PATHEXT`. Extension-less files (such as the `sh` shims npm creates next to `.cmd` files) are not launchable and are skipped.
- `.cmd` / `.bat` files are launched through `cmd.exe /d /s /c`. Unsafe arguments are rejected (`E_UNSAFE_ARGS`).
- Crash exit codes such as `0xC0000005` appear as negative integers.

## Gotchas

- **Do not name a header `Stdio.h`** (or anything that differs from a C standard header only by case). On case-insensitive macOS filesystems it can shadow system `<stdio.h>` and cause "Cyclic dependency in module" errors. This module's files are named `RNStdio.*` for this reason.
- The module name passed to `getEnforcing('RNStdio')` must match the native registration on **both** platforms (`RCT_EXPORT_MODULE(RNStdio)` on macOS, `REACT_TURBO_MODULE(..., L"RNStdio")` on Windows).
- A copy of the package inside `node_modules` does not update when you edit the original. Re-install or use a symlink (and configure Metro `watchFolders`).
- Choose a **unique id per process** and register handlers before `startProcess`.

## Security

This module executes whatever `command` you give it. If the command or arguments can come from files inside a project the user opens (for example a workspace settings file that configures a language server), **ask the user to trust the workspace before launching**. Otherwise cloning a repository could run attacker-chosen programs.

## Limitations

- No pseudo-terminal (PTY). Interactive programs that require a TTY won't behave like a terminal.
- stdio only. No TCP/socket transport.
- Data crosses the bridge as base64 strings. Fine for LSP-sized messages; profile before using for bulk transfers.
- Not available on iOS, Android, or Linux.

## Testing

A small smoke test (`echo` → stdout, unknown command → `E_NOT_FOUND`, stdin round trip via `cat` / `findstr`) is a good first check after any native change. Run it on both platforms, and also try:

- large output (several MB)
- paths containing spaces and non-ASCII characters
- `killProcess` on a long-running process
- force-quitting the app and checking for leftover processes
- a real server installed through npm (the `.cmd` path on Windows)

## License

MIT
