/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <cstdint>
#include <fstream>
#include "Logger.h"
#include "Platform.h"

#ifdef PLATFORM_WINDOWS
#include <direct.h>
#define SOFTGL_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define SOFTGL_MKDIR(p) mkdir(p, 0755)
#endif

namespace SoftGL {

class FileUtils {
 public:
  static bool exists(const std::string &path) {
    std::ifstream file(path);
    return file.good();
  }

  static void createDirectories(const std::string &dirPath) {
    size_t pos = (dirPath.size() >= 2 && dirPath[1] == ':') ? 2 : 0;
    while (pos < dirPath.size() && (dirPath[pos] == '/' || dirPath[pos] == '\\')) {
      pos++;
    }
    while (pos < dirPath.size()) {
      size_t sep = dirPath.find_first_of("/\\", pos);
      if (sep != pos) {
        std::string sub = (sep == std::string::npos) ? dirPath : dirPath.substr(0, sep);
        SOFTGL_MKDIR(sub.c_str());
      }
      if (sep == std::string::npos) {
        break;
      }
      pos = sep + 1;
    }
  }

  static std::vector<uint8_t> readBytes(const std::string &path) {
    std::vector<uint8_t> ret;
    std::ifstream file(path, std::ios::in | std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
      LOGE("failed to open file: %s", path.c_str());
      return ret;
    }

    size_t size = file.tellg();
    if (size <= 0) {
      LOGE("failed to read file, invalid size: %d", size);
      return ret;
    }

    ret.resize(size);

    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char *>(ret.data()), (std::streamsize) size);

    return ret;
  }

  static std::string readText(const std::string &path) {
    auto data = readBytes(path);
    if (data.empty()) {
      return "";
    }

    return {(char *) data.data(), data.size()};
  }

  static bool writeBytes(const std::string &path, const char *data, size_t length) {
    std::ofstream file(path, std::ios::out | std::ios::binary);
    if (!file.is_open()) {
      LOGE("failed to open file: %s", path.c_str());
      return false;
    }

    file.write(data, length);
    return true;
  }

  static bool writeText(const std::string &path, const std::string &str) {
    std::ofstream file(path, std::ios::out);
    if (!file.is_open()) {
      LOGE("failed to open file: %s", path.c_str());
      return false;
    }

    file.write(str.c_str(), str.length());
    file.close();

    return true;
  }
};

}
