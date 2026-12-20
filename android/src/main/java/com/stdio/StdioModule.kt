package com.stdio

import com.facebook.react.bridge.ReactApplicationContext

class StdioModule(reactContext: ReactApplicationContext) :
  NativeStdioSpec(reactContext) {

  override fun multiply(a: Double, b: Double): Double {
    return a * b
  }

  companion object {
    const val NAME = NativeStdioSpec.NAME
  }
}
