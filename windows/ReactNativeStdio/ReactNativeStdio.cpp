#include "pch.h"

#include "ReactNativeStdio.h"

namespace winrt::ReactNativeStdio
{

// See https://microsoft.github.io/react-native-windows/docs/native-platform for help writing native modules

void ReactNativeStdio::Initialize(React::ReactContext const &reactContext) noexcept {
  m_context = reactContext;
}

double ReactNativeStdio::multiply(double a, double b) noexcept {
  return a * b;
}

} // namespace winrt::ReactNativeStdio