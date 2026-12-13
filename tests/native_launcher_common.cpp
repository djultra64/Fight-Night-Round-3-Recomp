// Private game inputs never enter this test. Work by djultra64.
#include "common.h"
#include <iostream>
#include <stdexcept>
using namespace fnr3::launcher;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const fs::path dir = argv[1];
  const auto path = dir / "nested" / "test.bin";
  const Bytes data{'a', 'b', 'c'};
  auto expect = [](bool ok) { if (!ok) throw std::runtime_error("native helper contract failed"); };
  write_bytes(path, data);
  expect(read_bytes(path) == data);
  expect(sha256(data) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  expect(sha256_file(path) == sha256(data));
  expect(sha256(Bytes{}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  const Bytes bigger(4 * 1024 * 1024 + 63, 0xf0);
  write_bytes(path, bigger);
  expect(sha256_file(path) == sha256(bigger));
  write_json(path, Json{{"schema", 1}, {"text", " data "}});
  expect(read_json(path).at("text") == " data ");
  expect(path_from_utf8(path_utf8(path)) == path);
  try { read_bytes(dir / "missing"); return 3; } catch (const std::runtime_error&) {}
  std::cout << "Native launcher helpers passed\n";
}
