#pragma once

#include <string>
#include <string_view>

namespace hord {

// Kitty graphics commands may name a picture held in a file or in shared
// memory. The terminal exists twice, here and in the window, and a temporary
// file can only be read once, so this puts the picture itself in the stream.
class ImageFiles {
 public:
  std::string feed(std::string_view bytes);

 private:
  std::string held_;
};

}  // namespace hord
