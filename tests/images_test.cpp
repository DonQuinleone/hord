#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"
#include "host/imagefiles.h"

using hord::ImageFiles;

namespace {

std::string base64(const std::string& text) {
  // Only used for paths, through the program every system has.
  const auto command = "printf %s '" + text + "' | base64 | tr -d '\\n'";
  FILE* pipe = popen(command.c_str(), "r");
  char buffer[4096];
  const auto n = fread(buffer, 1, sizeof buffer, pipe);
  pclose(pipe);
  return {buffer, n};
}

std::string byByte(std::string_view text) {
  ImageFiles files;
  std::string out;
  for (const char c : text) out += files.feed({&c, 1});
  return out;
}

void write(const std::string& path, const std::string& text) { std::ofstream(path) << text; }
bool exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

}  // namespace

int main() {
  const char* base = std::getenv("TMPDIR");
  std::string directory = std::string(base ? base : "/tmp") + "/imXXXXXX";
  EXPECT_EQ(mkdtemp(directory.data()) != nullptr, true);

  const auto plain = directory + "/a.png";
  write(plain, "0123456");
  const auto named = [](const std::string& control, const std::string& name) {
    return "before\x1b_G" + control + ";" + base64(name) + "\x1b\\after\x1b[m";
  };
  // "MDEyMzQ1Ng==" is 0123456, "MTIz" is 123.
  EXPECT_EQ(byByte(named("a=T,f=100,t=f", plain)), "before\x1b_Ga=T,f=100,t=d;MDEyMzQ1Ng==\x1b\\after\x1b[m");
  EXPECT_EQ(byByte(named("f=100,t=f,O=1,S=3", plain)), "before\x1b_Gf=100,t=d;MTIz\x1b\\after\x1b[m");
  EXPECT_EQ(byByte(named("f=24,s=1,v=1,O=1,t=f", plain)), "before\x1b_Gf=24,s=1,v=1,t=d;MTIz\x1b\\after\x1b[m");
  EXPECT_EQ(exists(plain), true);

  // Only files named for the purpose are deleted.
  EXPECT_EQ(byByte(named("f=100,t=t,S=3,O=1", plain)), "before\x1b_Gf=100,t=d;MTIz\x1b\\after\x1b[m");
  EXPECT_EQ(exists(plain), true);
  const auto temporary = directory + "/tty-graphics-protocol-1";
  write(temporary, "123");
  EXPECT_EQ(byByte(named("f=100,t=t", temporary)), "before\x1b_Gf=100,t=d;MTIz\x1b\\after\x1b[m");
  EXPECT_EQ(exists(temporary), false);

  const auto folder = directory + "/tty-graphics-protocol";
  mkdir(folder.c_str(), 0700);
  write(folder + "/mine", "123");
  byByte(named("f=100,t=t", folder + "/mine"));
  EXPECT_EQ(exists(folder + "/mine"), true);

  // A few short commands cannot become an endless stream.
  const auto large = directory + "/large";
  write(large, std::string(4 * 1024 * 1024, 'x'));
  std::string flood;
  for (int i = 0; i < 200; ++i) flood += named("f=100,t=f", large);
  EXPECT_EQ(ImageFiles().feed(flood).size() < 64u * 1024 * 1024, true);

  const auto name = "/hord-test-" + std::to_string(getpid());
  const int fd = shm_open(name.c_str(), O_CREAT | O_RDWR, 0600);
  EXPECT_EQ(ftruncate(fd, 3), 0);
  auto* memory = static_cast<char*>(mmap(nullptr, 3, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
  std::copy_n("123", 3, memory);
  EXPECT_EQ(byByte(named("f=24,s=1,v=1,t=s", name)), "before\x1b_Gf=24,s=1,v=1,t=d;MTIz\x1b\\after\x1b[m");
  EXPECT_EQ(shm_open(name.c_str(), O_RDONLY, 0), -1);

  // Everything else passes through untouched.
  for (const std::string& text : {named("a=T,f=100,t=f", directory + "/missing"), named("a=T,t=f", "/dev/null"), named("a=T,t=f", directory),
                                 std::string("\x1b_Ga=T,f=24,s=1,v=1;/wAA\x1b\\\x1b[31mred\x1b_Gm=1;AAAA\x1b\\"), "x\x1b_G" + std::string(20000, 'a') + "z",
                                 "x\x1b_Gt=f;" + std::string(20000, 'a') + "z"}) {
    EXPECT_EQ(byByte(text), text);
  }
}
