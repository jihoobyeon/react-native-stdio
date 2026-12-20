#pragma once

#include "pch.h"
#include "resource.h"

#if __has_include("codegen/NativeReactNativeStdioDataTypes.g.h")
  #include "codegen/NativeReactNativeStdioDataTypes.g.h"
#endif
// Note: The following lines use Mustache template syntax which will be processed during
// project generation to produce standard C++ code. If existing codegen spec files are found,
// use the actual filename; otherwise use conditional includes.
#if __has_include("codegen/NativeReactNativeStdioSpec.g.h")
  #include "codegen/NativeReactNativeStdioSpec.g.h"
#endif

#include "NativeModules.h"

namespace winrt::ReactNativeStdio
{

// See https://microsoft.github.io/react-native-windows/docs/native-platform for help writing native modules

REACT_TURBO_MODULE(ReactNativeStdio)
struct ReactNativeStdio
{
  // Note: Mustache template syntax below will be processed during project generation
  // to produce standard C++ code based on detected codegen files.
#if __has_include("codegen/NativeReactNativeStdioSpec.g.h")
  using ModuleSpec = ReactNativeStdioCodegen::ReactNativeStdioSpec;
#endif

  struct State;

  REACT_INIT(Initialize)
  void Initialize(React::ReactContext const &reactContext) noexcept;

  REACT_METHOD(startProcess)
  void startProcess(double id, std::string command, std::vector<std::string> const& args, std::string cwd, std::string env, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept;

  REACT_METHOD(writeStdin)
  void writeStdin(double id, std::string bytes, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept;

  REACT_METHOD(closeStdin)
  void closeStdin(double id, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept;

  REACT_METHOD(killProcess)
  void killProcess(double id, winrt::Microsoft::ReactNative::ReactPromise<void>&& result) noexcept;

  REACT_EVENT(onStdout)
  std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndBytes)> onStdout;

  REACT_EVENT(onStderr)
  std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndBytes)> onStderr;

  REACT_EVENT(onExit)
  std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndCode)> onExit;

  REACT_EVENT(onError)
  std::function<void(ReactNativeStdioCodegen::StdioSpec_IdAndError)> onError;

private:
  React::ReactContext m_context;
  std::shared_ptr<State> m_state;
};

} // namespace winrt::ReactNativeStdio