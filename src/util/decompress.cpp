#include "util/decompress.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "bzip2/bzlib.h"
#include "miniz/miniz.h"
#define XZ_USE_CRC64 // xz.h declares its CRC-64 only then
#include "xz/xz.h"
#include "zstd/zstd.h"

namespace mud {
namespace {

// The file, read in blocks: `data` and `size` are what is read and not used yet.
class Input {
public:
  explicit Input(const std::filesystem::path& file) : in_(file, std::ios::binary) {}

  bool good() const { return in_.is_open(); }

  // Reads on when everything is used. False at the end of the file.
  bool fill() {
    if (begin_ == end_) {
      in_.read(block_.data(), static_cast<std::streamsize>(block_.size()));
      begin_ = 0;
      end_ = static_cast<std::size_t>(std::max<std::streamsize>(in_.gcount(), 0));
    }
    return begin_ != end_;
  }
  bool failed() const { return in_.bad(); }
  char* data() { return block_.data() + begin_; }
  std::size_t size() const { return end_ - begin_; }
  void use(std::size_t count) { begin_ += count; }

  // The next byte, or -1 at the end.
  int byte() {
    if (!fill()) {
      return -1;
    }
    return static_cast<unsigned char>(block_[begin_++]);
  }

  // The first bytes of the file, without using them. Called before anything else.
  std::string_view head() {
    fill();
    return {data(), size()};
  }

private:
  std::ifstream in_;
  std::array<char, 65536> block_{};
  std::size_t begin_ = 0;
  std::size_t end_ = 0;
};

std::unexpected<Error> cut_short(std::string_view format) {
  return fail("its " + std::string(format) + " data ends too early");
}

std::unexpected<Error> damaged(std::string_view format) {
  return fail("its " + std::string(format) + " data is damaged");
}

unsigned clamped(std::size_t size) {
  return static_cast<unsigned>(std::min<std::size_t>(size, std::numeric_limits<unsigned>::max()));
}

class Plain : public ByteStream {
public:
  explicit Plain(std::unique_ptr<Input> input) : input_(std::move(input)) {}

  Result<std::size_t> read(char* into, std::size_t size) override {
    if (!input_->fill()) {
      return input_->failed() ? Result<std::size_t>(fail("it cannot be read")) : 0;
    }
    const std::size_t count = std::min(size, input_->size());
    std::copy_n(input_->data(), count, into);
    input_->use(count);
    return count;
  }

private:
  std::unique_ptr<Input> input_;
};

// RFC 1952: members one after the other, each a header, deflate data, a CRC-32 and a length.
class Gzip : public ByteStream {
public:
  explicit Gzip(std::unique_ptr<Input> input) : input_(std::move(input)) {
    ready_ = mz_inflateInit2(&stream_, -MZ_DEFAULT_WINDOW_BITS) == MZ_OK;
  }
  ~Gzip() override { mz_inflateEnd(&stream_); }
  Gzip(const Gzip&) = delete;
  Gzip& operator=(const Gzip&) = delete;

  Result<std::size_t> read(char* into, std::size_t size) override {
    if (!ready_) {
      return fail("not enough memory");
    }
    while (!done_) {
      if (!in_member_) {
        if (auto begun = begin_member(); !begun) {
          return std::unexpected(begun.error());
        }
        continue;
      }
      if (!input_->fill()) {
        return cut_short("gzip");
      }
      stream_.next_in = reinterpret_cast<unsigned char*>(input_->data());
      stream_.avail_in = clamped(input_->size());
      stream_.next_out = reinterpret_cast<unsigned char*>(into);
      stream_.avail_out = clamped(size);
      const unsigned room = stream_.avail_out;
      const unsigned given = stream_.avail_in;
      const int status = mz_inflate(&stream_, MZ_SYNC_FLUSH);
      input_->use(given - stream_.avail_in);
      const std::size_t made = room - stream_.avail_out;
      crc_ = mz_crc32(crc_, reinterpret_cast<const unsigned char*>(into), made);
      length_ += static_cast<std::uint32_t>(made);
      if (status == MZ_STREAM_END) {
        if (auto ended = end_member(); !ended) {
          return std::unexpected(ended.error());
        }
      } else if (status != MZ_OK && status != MZ_BUF_ERROR) {
        return damaged("gzip");
      }
      if (made > 0) {
        return made;
      }
    }
    return 0;
  }

private:
  Result<void> begin_member() {
    const int first = input_->byte();
    if (first != 0x1f || input_->byte() != 0x8b) {
      if (members_ == 0) {
        return damaged("gzip");
      }
      done_ = true; // what follows the last member is not gzip's: padding, as a tape has
      return {};
    }
    const int method = input_->byte();
    const int flags = input_->byte();
    for (int skipped = 0; skipped < 6; ++skipped) { // time, extra flags, system
      input_->byte();
    }
    if (method != 8 || flags < 0 || (flags & 0xe0) != 0) {
      return damaged("gzip");
    }
    if ((flags & 4) != 0) { // extra field
      const int low = input_->byte();
      const int high = input_->byte();
      for (int left = low + 256 * high; left > 0; --left) {
        input_->byte();
      }
    }
    for (const int text : {8, 16}) { // the file's name, a comment: each ends with a zero byte
      if ((flags & text) != 0) {
        while (input_->byte() > 0) {
        }
      }
    }
    if ((flags & 2) != 0) { // the header's checksum
      input_->byte();
      input_->byte();
    }
    if (!input_->fill()) {
      return cut_short("gzip");
    }
    if (members_ > 0 && mz_inflateReset(&stream_) != MZ_OK) {
      return damaged("gzip");
    }
    ++members_;
    crc_ = MZ_CRC32_INIT;
    length_ = 0;
    in_member_ = true;
    return {};
  }

  Result<void> end_member() {
    in_member_ = false;
    std::uint32_t trailer[2] = {};
    for (std::uint32_t& value : trailer) {
      for (int shift = 0; shift < 32; shift += 8) {
        const int byte = input_->byte();
        if (byte < 0) {
          return cut_short("gzip");
        }
        value |= static_cast<std::uint32_t>(byte) << shift;
      }
    }
    if (trailer[0] != static_cast<std::uint32_t>(crc_) || trailer[1] != length_) {
      return damaged("gzip");
    }
    return {};
  }

  std::unique_ptr<Input> input_;
  mz_stream stream_{};
  mz_ulong crc_ = MZ_CRC32_INIT;
  std::uint32_t length_ = 0;
  std::size_t members_ = 0;
  bool ready_ = false;
  bool in_member_ = false;
  bool done_ = false;
};

class Bzip2 : public ByteStream {
public:
  explicit Bzip2(std::unique_ptr<Input> input) : input_(std::move(input)) {}
  ~Bzip2() override { end(); }
  Bzip2(const Bzip2&) = delete;
  Bzip2& operator=(const Bzip2&) = delete;

  Result<std::size_t> read(char* into, std::size_t size) override {
    while (true) {
      if (!input_->fill()) {
        return open_ ? Result<std::size_t>(cut_short("bzip2")) : 0;
      }
      if (!open_) {
        // Streams may follow each other (pbzip2 writes them so); other bytes after one are not
        // bzip2's.
        if (streams_ > 0 && *input_->data() != 'B') {
          return 0;
        }
        stream_ = {};
        if (BZ2_bzDecompressInit(&stream_, 0, 0) != BZ_OK) {
          return fail("not enough memory");
        }
        open_ = true;
        ++streams_;
      }
      stream_.next_in = input_->data();
      stream_.avail_in = clamped(input_->size());
      stream_.next_out = into;
      stream_.avail_out = clamped(size);
      const unsigned given = stream_.avail_in;
      const unsigned room = stream_.avail_out;
      const int status = BZ2_bzDecompress(&stream_);
      input_->use(given - stream_.avail_in);
      const std::size_t made = room - stream_.avail_out;
      if (status == BZ_STREAM_END) {
        end();
      } else if (status != BZ_OK) {
        return damaged("bzip2");
      }
      if (made > 0) {
        return made;
      }
    }
  }

private:
  void end() {
    if (std::exchange(open_, false)) {
      BZ2_bzDecompressEnd(&stream_);
    }
  }

  std::unique_ptr<Input> input_;
  bz_stream stream_{};
  std::size_t streams_ = 0;
  bool open_ = false;
};

class Xz : public ByteStream {
public:
  explicit Xz(std::unique_ptr<Input> input) : input_(std::move(input)) {
    xz_crc32_init();
    xz_crc64_init();
    constexpr std::uint32_t most = 1U << 30; // of memory, taken only when the file asks for it
    decoder_ = xz_dec_init(XZ_DYNALLOC, most);
  }
  ~Xz() override { xz_dec_end(decoder_); }
  Xz(const Xz&) = delete;
  Xz& operator=(const Xz&) = delete;

  Result<std::size_t> read(char* into, std::size_t size) override {
    if (decoder_ == nullptr) {
      return fail("not enough memory");
    }
    while (!done_) {
      const bool more = input_->fill();
      xz_buf buffer{};
      buffer.in = reinterpret_cast<const std::uint8_t*>(input_->data());
      buffer.in_size = input_->size();
      buffer.out = reinterpret_cast<std::uint8_t*>(into);
      buffer.out_size = size;
      const xz_ret status = xz_dec_catrun(decoder_, &buffer, more ? 0 : 1);
      input_->use(buffer.in_pos);
      if (status == XZ_STREAM_END) {
        done_ = true;
      } else if (status == XZ_BUF_ERROR) {
        if (!more) {
          return cut_short("xz");
        }
      } else if (status == XZ_MEM_ERROR || status == XZ_MEMLIMIT_ERROR) {
        return fail("unpacking its xz data needs too much memory");
      } else if (status != XZ_OK && status != XZ_UNSUPPORTED_CHECK) {
        return damaged("xz");
      }
      if (buffer.out_pos > 0) {
        return buffer.out_pos;
      }
    }
    return 0;
  }

private:
  std::unique_ptr<Input> input_;
  xz_dec* decoder_ = nullptr;
  bool done_ = false;
};

class Zstd : public ByteStream {
public:
  explicit Zstd(std::unique_ptr<Input> input)
      : input_(std::move(input)), stream_(ZSTD_createDStream()) {}
  ~Zstd() override { ZSTD_freeDStream(stream_); }
  Zstd(const Zstd&) = delete;
  Zstd& operator=(const Zstd&) = delete;

  Result<std::size_t> read(char* into, std::size_t size) override {
    if (stream_ == nullptr) {
      return fail("not enough memory");
    }
    ZSTD_outBuffer out{into, size, 0};
    while (out.pos == 0) {
      const bool more = input_->fill();
      if (!more && whole_) {
        return 0;
      }
      ZSTD_inBuffer in{input_->data(), input_->size(), 0};
      const std::size_t left = ZSTD_decompressStream(stream_, &out, &in);
      input_->use(in.pos);
      if (ZSTD_isError(left) != 0) {
        return damaged("zstd");
      }
      whole_ = left == 0; // at the end of a frame; another may follow
      if (!more && !whole_ && out.pos == 0) {
        return cut_short("zstd");
      }
    }
    return out.pos;
  }

private:
  std::unique_ptr<Input> input_;
  ZSTD_DStream* stream_ = nullptr;
  bool whole_ = false;
};

} // namespace

Result<std::unique_ptr<ByteStream>> open_decompressed(const std::filesystem::path& file) {
  auto input = std::make_unique<Input>(file);
  if (!input->good()) {
    return fail("it cannot be opened");
  }
  using namespace std::string_view_literals;
  const std::string_view head = input->head();
  if (head.starts_with("\x1f\x8b"sv)) {
    return std::make_unique<Gzip>(std::move(input));
  }
  if (head.starts_with("BZh"sv)) {
    return std::make_unique<Bzip2>(std::move(input));
  }
  if (head.starts_with("\xfd" "7zXZ\0"sv)) {
    return std::make_unique<Xz>(std::move(input));
  }
  if (head.starts_with("\x28\xb5\x2f\xfd"sv)) {
    return std::make_unique<Zstd>(std::move(input));
  }
  return std::make_unique<Plain>(std::move(input));
}

} // namespace mud
