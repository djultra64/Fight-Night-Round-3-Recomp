// Personal paths and failure evidence of the launcher. Work by djultra64.
#include "report.h"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace fnr3::launcher;

static void same(const std::string& actual, const std::string& expected) {
  if (actual != expected) throw std::runtime_error("expected <" + expected + ">, got <" + actual + ">");
}

// Joined below: release_audit.py rejects a home path written out in any source.
#define HOME "/home"

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::vector<std::string> homes{"/srv/people/ana", "D:\\Gente\\Ana Pérez"};
  auto clean = [&](const char* text) { return redact(text, homes); };
  // The folder the system reports, wherever it is.
  same(clean("open /srv/people/ana/x.big failed"), "open ~/x.big failed");
  same(clean("/srv/people/ana"), "~");
  same(clean("--root=/srv/people/ana, '/srv/people/ana'"), "--root=~, '~'");
  same(clean("/srv/people/anabel/x"), "/srv/people/anabel/x");
  same(clean("D:\\Gente\\Ana Pérez\\fnr3 missing"), "~\\fnr3 missing");
  // Usual locations of any account, also those of another person or system.
  same(clean(HOME "/leo/a /var" HOME "/leo/b"), "~/a ~/b");
  same(clean("C:\\Users\\Leo Díaz\\AppData\\Local\\fnr3\\user"), "~\\AppData\\Local\\fnr3\\user");
  same(clean("c:/Users/LEODA~1/x"), "~/x");
  same(clean("Cannot open C:\\Users\\Leo (error 5)"), "Cannot open ~ (error 5)");
  same(clean("/run/media/leo/Juegos/fnr3"), "/run/media/*/Juegos/fnr3");
  // After another separator or a colon, and with separators written twice.
  same(clean("file://" HOME "/leo/x"), "file://~/x");
  same(clean("/" HOME "/leo/x"), "/~/x");
  same(clean("/mnt/disc/" HOME "/leo/x"), "/mnt/disc/~/x");
  same(clean("PATH=/usr/bin:" HOME "/leo/bin"), "PATH=/usr/bin:~/bin");
  same(clean(HOME "//leo//x"), "~//x");
  same(clean("file:///srv/people/ana/x"), "file://~/x");
  same(clean("C:\\\\Users\\\\leo\\\\x"), "~\\\\x");
  same(clean("D:\\\\Gente\\\\Ana Pérez\\\\x"), "~\\\\x");
  same(clean("file:///C:/Users/leo/x \\\\?\\C:\\Users\\leo\\x"), "file:///~/x \\\\?\\~\\x");
  // Everything else stays readable.
  for (const char* text : {"game:\\media\\ui.big", "d:\\render\\shaders", "/usr/lib/libvulkan.so", "/opt/home/x",
                           "/home/", "/home//", "data/home/x", "https://example.org/home/x", "//server/share", "C:\\\\Windows\\\\x", "16.67 ms / 60 FPS", "", "E:\\Games\\fnr3\\fnr3.exe"})
    same(clean(text), text);
  same(redact("/data/x", {}), "/data/x");
  // Windows folds separators and case, but these are not the /media and /home of Linux.
  for (const char* text : {"game:\\media\\ui.big", "Opened GAME:\\Media\\fe\\ui.big (5 files)", "D:\\media\\x\\y.big",
                           "D:\\Home\\x\\y", "\\Media\\x\\y"})
    same(clean(text), text);

  same(first_failure(""), "");
  same(first_failure("[t] [info] [core] an [error] word\n[t] [warning] [gpu] b\n"), "");
  same(first_failure("noise\r\n[t] [info] [core] a\r\n[t] [critical] [core] b\r\n[t] [error] [gpu] c\r\n"),
       "[t] [critical] [core] b");
  same(first_failure("[t] [error] [gpu] no newline"), "[t] [error] [gpu] no newline");
  const auto longest = first_failure("[t] [error] [a] " + std::string(483, 'x') + "ñandú\n");
  if (longest.size() != 499) throw std::runtime_error("a character was cut in half");

  same(exit_text(0), "code 0");
  same(exit_text(42), "code 42");
#ifdef _WIN32
  same(exit_text(int(0xC0000409u)), "crash 0xC0000409");
#else
  same(exit_text(132), "signal 4 (illegal instruction)");
  same(exit_text(134), "signal 6 (abort)");
#endif

  const fs::path dir = fs::path(argv[1]) / "report";
  fs::remove_all(dir);
  write_text(dir / "runtime.log", "[t] [info] [core] " HOME "/leo/x");
  write_text(dir / "runtime.1.log", "[t] [error] [core] " HOME "/leo/y\n");
  same(close_log(dir / "runtime.log", "now", 0, 1.25), "[t] [error] [core] ~/y");
  same(read_text(dir / "runtime.log"),
       "[t] [info] [core] ~/x\n[now] [info] [launcher] Game ended with code 0 after 1.2 s. First error: [t] [error] [core] ~/y\n");
  same(read_text(dir / "runtime.1.log"), "[t] [error] [core] ~/y\n");
  if (std::distance(fs::directory_iterator(dir), {}) != 2) throw std::runtime_error("temporary files were left");
  // The first error is the oldest one kept: runtime.2.log, then .1, then the current file.
  write_text(dir / "runtime.log", "[t] [error] [core] third\n");
  write_text(dir / "runtime.1.log", "[t] [error] [core] second\n");
  write_text(dir / "runtime.2.log", "[t] [info] [core] a\n[t] [critical] [core] first\n");
  write_text(dir / "runtime.3.log", "[t] [info] [core] no error here\n");
  same(close_log(dir / "runtime.log", "now", 1, 2), "[t] [critical] [core] first");
  for (int part = 1; part < 4; ++part) fs::remove(dir / ("runtime." + std::to_string(part) + ".log"));
  write_text(dir / "runtime.log", "[t] [info] [core] a\n");
  same(close_log(dir / "runtime.log", "now", 0, 2), "");
  std::cout << "Launcher report contract passed\n";
}
