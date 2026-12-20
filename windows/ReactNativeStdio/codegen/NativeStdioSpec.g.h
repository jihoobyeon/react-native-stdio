
/*
 * This file is auto-generated from a NativeModule spec file in js.
 *
 * This is a C++ Spec class that should be used with MakeTurboModuleProvider to register native modules
 * in a way that also verifies at compile time that the native module matches the interface required
 * by the TurboModule JS spec.
 */
#pragma once
// clang-format off

// #include "NativeStdioDataTypes.g.h" before this file to use the generated type definition
#include <NativeModules.h>
#include <tuple>

namespace ReactNativeStdioCodegen {

inline winrt::Microsoft::ReactNative::FieldMap GetStructInfo(StdioSpec_IdAndBytes*) noexcept {
    winrt::Microsoft::ReactNative::FieldMap fieldMap {
        {L"id", &StdioSpec_IdAndBytes::id},
        {L"bytes", &StdioSpec_IdAndBytes::bytes},
    };
    return fieldMap;
}

inline winrt::Microsoft::ReactNative::FieldMap GetStructInfo(StdioSpec_IdAndCode*) noexcept {
    winrt::Microsoft::ReactNative::FieldMap fieldMap {
        {L"id", &StdioSpec_IdAndCode::id},
        {L"code", &StdioSpec_IdAndCode::code},
    };
    return fieldMap;
}

inline winrt::Microsoft::ReactNative::FieldMap GetStructInfo(StdioSpec_IdAndError*) noexcept {
    winrt::Microsoft::ReactNative::FieldMap fieldMap {
        {L"id", &StdioSpec_IdAndError::id},
        {L"message", &StdioSpec_IdAndError::message},
    };
    return fieldMap;
}

struct StdioSpec : winrt::Microsoft::ReactNative::TurboModuleSpec {
  static constexpr auto methods = std::tuple{
      Method<void(double, std::string, std::vector<std::string>, std::string, std::string, Promise<void>) noexcept>{0, L"startProcess"},
      Method<void(double, std::string, Promise<void>) noexcept>{1, L"writeStdin"},
      Method<void(double, Promise<void>) noexcept>{2, L"closeStdin"},
      Method<void(double, Promise<void>) noexcept>{3, L"killProcess"},
      EventEmitter<void(StdioSpec_IdAndBytes)>{4, L"onStdout"},
      EventEmitter<void(StdioSpec_IdAndBytes)>{5, L"onStderr"},
      EventEmitter<void(StdioSpec_IdAndCode)>{6, L"onExit"},
      EventEmitter<void(StdioSpec_IdAndError)>{7, L"onError"},
  };

  template <class TModule>
  static constexpr void ValidateModule() noexcept {
    constexpr auto methodCheckResults = CheckMethods<TModule, StdioSpec>();

    REACT_SHOW_METHOD_SPEC_ERRORS(
          0,
          "startProcess",
          "    REACT_METHOD(startProcess) void startProcess(double id, std::string command, std::vector<std::string> const & args, std::string cwd, std::string env, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n"
          "    REACT_METHOD(startProcess) static void startProcess(double id, std::string command, std::vector<std::string> const & args, std::string cwd, std::string env, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n");
    REACT_SHOW_METHOD_SPEC_ERRORS(
          1,
          "writeStdin",
          "    REACT_METHOD(writeStdin) void writeStdin(double id, std::string bytes, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n"
          "    REACT_METHOD(writeStdin) static void writeStdin(double id, std::string bytes, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n");
    REACT_SHOW_METHOD_SPEC_ERRORS(
          2,
          "closeStdin",
          "    REACT_METHOD(closeStdin) void closeStdin(double id, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n"
          "    REACT_METHOD(closeStdin) static void closeStdin(double id, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n");
    REACT_SHOW_METHOD_SPEC_ERRORS(
          3,
          "killProcess",
          "    REACT_METHOD(killProcess) void killProcess(double id, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n"
          "    REACT_METHOD(killProcess) static void killProcess(double id, ::React::ReactPromise<void> &&result) noexcept { /* implementation */ }\n");
    REACT_SHOW_EVENTEMITTER_SPEC_ERRORS(
          4,
          "onStdout",
          "    REACT_EVENT(onStdout) std::function<void(StdioSpec_IdAndBytes)> onStdout;\n");
    REACT_SHOW_EVENTEMITTER_SPEC_ERRORS(
          5,
          "onStderr",
          "    REACT_EVENT(onStderr) std::function<void(StdioSpec_IdAndBytes)> onStderr;\n");
    REACT_SHOW_EVENTEMITTER_SPEC_ERRORS(
          6,
          "onExit",
          "    REACT_EVENT(onExit) std::function<void(StdioSpec_IdAndCode)> onExit;\n");
    REACT_SHOW_EVENTEMITTER_SPEC_ERRORS(
          7,
          "onError",
          "    REACT_EVENT(onError) std::function<void(StdioSpec_IdAndError)> onError;\n");
  }
};

} // namespace ReactNativeStdioCodegen
