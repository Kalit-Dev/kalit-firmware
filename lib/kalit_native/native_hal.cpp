#ifdef KALIT_NATIVE
#include "native_hal.h"
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

namespace kalit {
namespace native {

size_t StdioLink::read(uint8_t* buf, size_t cap) {
  struct pollfd p = {0, POLLIN, 0};
  if (poll(&p, 1, 2) <= 0) return 0;
  const ssize_t n = ::read(0, buf, cap);
  if (n <= 0) {
    eof = true;
    return 0;
  }
  return (size_t)n;
}

void StdioLink::write(const uint8_t* buf, size_t n) {
  fwrite(buf, 1, n, stdout);
  fflush(stdout);
}

void StderrLog::line(const char* text) {
  fprintf(stderr, "%s\n", text);
  fflush(stderr);
}

FileStore::FileStore(std::string dir) : dir_(std::move(dir)) { fs::create_directories(dir_); }

std::string FileStore::path(const char* key) const { return dir_ + "/" + key; }

bool FileStore::get(const char* key, uint8_t* buf, size_t cap, size_t* n) {
  std::ifstream f(path(key), std::ios::binary);
  if (!f) return false;
  f.seekg(0, std::ios::end);
  const std::streamoff size = f.tellg();
  if (size < 0 || (size_t)size > cap) return false;
  f.seekg(0);
  f.read(reinterpret_cast<char*>(buf), size);
  *n = (size_t)size;
  return true;
}

bool FileStore::put(const char* key, const uint8_t* buf, size_t n) {
  const std::string tmp = path(key) + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(buf), (std::streamsize)n);
    if (!f) return false;
  }
  std::error_code ec;
  fs::rename(tmp, path(key), ec);  // atomik almashtirish
  return !ec;
}

void FileStore::erase(const char* key) {
  std::error_code ec;
  fs::remove(path(key), ec);
}

void FileStore::eraseAll() {
  std::error_code ec;
  for (auto& e : fs::directory_iterator(dir_, ec)) fs::remove(e.path(), ec);
}

void OsRng::fill(uint8_t* buf, size_t n) {
  FILE* f = fopen("/dev/urandom", "rb");
  if (!f || fread(buf, 1, n, f) != n) {
    fprintf(stderr, "FATAL: no entropy\n");
    abort();
  }
  fclose(f);
}

uint32_t SteadyClock::ms() {
  using namespace std::chrono;
  return (uint32_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void SteadyClock::delay_ms(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

Press AutoButton::poll() {
  if (!armed_) {
    armed_ = true;
    armed_at_ = clock_.ms();
    return Press::None;
  }
  if (clock_.ms() - armed_at_ < kGuardWaitMs) return Press::None;
  armed_ = false;
  return press_;
}

}  // namespace native
}  // namespace kalit
#endif  // KALIT_NATIVE
