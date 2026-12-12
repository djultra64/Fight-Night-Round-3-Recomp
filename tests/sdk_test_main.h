// SDK tests that load a plugin need the same Windows CRT startup as the game.
// Work by djultra64.
#pragma once
#include <exception>
#include <iostream>
#ifdef _WIN32
#include <filesystem>
#include <string>
#include <vector>
#endif

static void RunSdkTest(int argc, char** argv);

#ifdef _WIN32
// The SDK locates the plugin via _get_wpgmptr. A narrow main can leave the
// wide program path uninitialized and abort before the first test assertion.
int wmain(int argc, wchar_t** wide) try {
  std::vector<std::u8string> strings;
  std::vector<char*> argv;
  strings.reserve(argc);
  for (int i = 0; i < argc; ++i) {
    strings.push_back(std::filesystem::path(wide[i]).u8string());
    argv.push_back(reinterpret_cast<char*>(strings.back().data()));
  }
  argv.push_back(nullptr);
  RunSdkTest(argc, argv.data());
#else
int main(int argc, char** argv) try {
  RunSdkTest(argc, argv);
#endif
  return 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << '\n';
  return 1;
}
