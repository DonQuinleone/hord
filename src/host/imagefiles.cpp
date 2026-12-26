#include "host/imagefiles.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hord {

namespace {

constexpr std::string_view kStart = "\x1b_G";
constexpr std::string_view kEnd = "\x1b\\";
constexpr size_t kMaxCommand = 16 * 1024;
constexpr size_t kMaxPicture = 48 * 1024 * 1024;
constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encode(std::string_view bytes) {
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (size_t i = 0; i < bytes.size(); i += 3) {
    const size_t n = std::min<size_t>(3, bytes.size() - i);
    uint32_t group = 0;
    for (size_t j = 0; j < 3; ++j) group = group << 8 | (j < n ? static_cast<uint8_t>(bytes[i + j]) : 0);
    for (size_t j = 0; j < 4; ++j) out += j <= n ? kDigits[group >> (18 - 6 * j) & 63] : '=';
  }
  return out;
}

std::optional<std::string> decode(std::string_view text) {
  std::string out;
  uint32_t group = 0;
  int bits = 0;
  for (const char c : text) {
    if (c == '=') break;
    const auto digit = kDigits.find(c);
    if (digit == std::string_view::npos) return {};
    group = group << 6 | static_cast<uint32_t>(digit);
    if ((bits += 6) >= 8) out += static_cast<char>(group >> (bits -= 8) & 255);
  }
  return out;
}

std::string resolve(const std::string& path) {
  char* real = realpath(path.c_str(), nullptr);
  const std::string result = real ? real : "";
  std::free(real);
  return result;
}

bool inside(const std::string& path, const std::string& directory) {
  const auto real = resolve(directory);
  return !real.empty() && path.starts_with(real + "/");
}

// The protocol only allows deleting files that are plainly meant for it.
bool disposable(const std::string& path) {
  const char* temporary = std::getenv("TMPDIR");
  return path.find("tty-graphics-protocol", path.rfind('/')) != std::string::npos &&
         (inside(path, "/tmp") || inside(path, "/var/tmp") || inside(path, "/dev/shm") || (temporary && inside(path, temporary)));
}

std::optional<std::string> readFrom(int fd, bool regular, uint64_t offset, uint64_t size) {
  struct stat info {};
  std::optional<std::string> result;
  if (fstat(fd, &info) == 0 && (!regular || S_ISREG(info.st_mode)) && offset < static_cast<uint64_t>(info.st_size)) {
    const uint64_t left = static_cast<uint64_t>(info.st_size) - offset;
    size = size == 0 ? left : std::min(size, left);
    if (size <= kMaxPicture) {
      // macOS shared memory can only be mapped, and only from the start.
      void* map = mmap(nullptr, offset + size, PROT_READ, MAP_SHARED, fd, 0);
      if (map != MAP_FAILED) {
        result.emplace(static_cast<const char*>(map) + offset, size);
        munmap(map, offset + size);
      }
    }
  }
  close(fd);
  return result;
}

using Keys = std::map<char, std::string>;

Keys parse(std::string_view control) {
  Keys keys;
  while (!control.empty()) {
    const auto entry = control.substr(0, control.find(','));
    control.remove_prefix(std::min(control.size(), entry.size() + 1));
    if (entry.size() > 2 && entry[1] == '=') keys[entry[0]] = entry.substr(2);
  }
  return keys;
}

uint64_t number(const Keys& keys, char key) {
  const auto it = keys.find(key);
  return it == keys.end() ? 0 : std::strtoull(it->second.c_str(), nullptr, 10);
}

std::optional<std::string> load(const Keys& keys, const std::string& medium, const std::string& name) {
  uint64_t size = number(keys, 'S');
  const uint64_t format = keys.contains('f') ? number(keys, 'f') : 32;
  // Shared memory is rounded up to whole pages, but raw pixels say how long they are.
  const uint64_t width = std::min<uint64_t>(number(keys, 's'), 65535), height = std::min<uint64_t>(number(keys, 'v'), 65535);
  if (size == 0 && !keys.contains('o') && (format == 24 || format == 32)) size = width * height * (format / 8);
  const uint64_t offset = std::min<uint64_t>(number(keys, 'O'), INT32_MAX);
  if (name.find('\0') != std::string::npos) return {};

  if (medium == "s") {
    const int fd = shm_open(name.c_str(), O_RDONLY, 0);
    if (fd < 0) return {};
    auto result = readFrom(fd, false, offset, size);
    if (result) shm_unlink(name.c_str());
    return result;
  }
  const auto path = resolve(name);
  if (path.empty() || path.starts_with("/proc/") || path.starts_with("/sys/") ||
      (path.starts_with("/dev/") && !path.starts_with("/dev/shm/"))) {
    return {};
  }
  const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
  if (fd < 0) return {};
  auto result = readFrom(fd, true, offset, size);
  if (result && medium == "t" && disposable(path)) unlink(path.c_str());
  return result;
}

}  // namespace

std::string ImageFiles::feed(std::string_view bytes) {
  if (held_.empty() && bytes.find('\x1b') == std::string_view::npos) return std::string(bytes);
  held_ += bytes;
  std::string out;
  size_t at = 0;
  while (true) {
    const auto begin = held_.find(kStart, at);
    if (begin == std::string::npos) {
      size_t rest = held_.size();
      for (const size_t partial : {size_t(2), size_t(1)}) {
        if (rest - at >= partial && std::string_view(held_).ends_with(kStart.substr(0, partial))) {
          rest -= partial;
          break;
        }
      }
      out.append(held_, at, rest - at);
      at = rest;
      break;
    }
    out.append(held_, at, begin - at);
    at = begin;
    const bool tooLong = held_.size() - begin > kMaxCommand;
    const auto control = held_.find_first_of(";\x1b", begin + kStart.size());
    if (control == std::string::npos && !tooLong) break;
    Keys keys;
    if (control != std::string::npos) keys = parse(std::string_view(held_).substr(begin + kStart.size(), control - begin - kStart.size()));
    const auto medium = keys.contains('t') ? keys['t'] : "d";
    if (medium != "f" && medium != "t" && medium != "s") {
      out.append(kStart);
      at += kStart.size();
      continue;
    }
    const auto end = held_.find(kEnd, control);
    if (end == std::string::npos && !tooLong) break;
    std::optional<std::string> picture;
    if (end != std::string::npos && held_[control] == ';' && out.size() < kMaxPicture) {
      if (const auto name = decode(std::string_view(held_).substr(control + 1, end - control - 1))) picture = load(keys, medium, *name);
    }
    if (!picture) {
      // The terminal refuses it, and the program falls back to sending the data.
      out.append(kStart);
      at += kStart.size();
      continue;
    }
    out.append(kStart);
    for (const auto& [key, value] : keys) {
      if (key != 't' && key != 'S' && key != 'O' && key != 'm') out.append({key, '='}).append(value).append(",");
    }
    out.append("t=d;").append(encode(*picture)).append(kEnd);
    at = end + kEnd.size();
  }
  held_.erase(0, at);
  return out;
}

}  // namespace hord
