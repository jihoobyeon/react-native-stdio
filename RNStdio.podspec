require "json"

package = JSON.parse(File.read(File.join(__dir__, "package.json")))

Pod::Spec.new do |s|
  s.name         = "RNStdio"
  s.version      = package["version"]
  s.summary      = package["description"]
  s.homepage     = package["homepage"]
  s.license      = package["license"]
  s.authors      = package["author"]

  s.platforms    = { :osx => "14.0" }
  s.source       = { :git => "https://github.com/jihoobyeon/react-native-stdio.git", :tag => "v#{s.version}" }

  s.source_files = "macos/**/*.{h,m,mm,swift,cpp}"
  s.private_header_files = "macos/**/*.h"

  install_modules_dependencies(s)
end
