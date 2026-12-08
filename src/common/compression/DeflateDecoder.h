#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace peare {
namespace compression {

// Sequential byte source used by the raw Deflate decoder. It permits callers
// such as ZIP to decode directly from a positioned store without first copying
// the whole compressed member into memory.
class InflateInput {
public:
    virtual ~InflateInput() {}
    virtual bool readByte(std::uint8_t* value) = 0;
    virtual std::size_t consumed() const = 0;
    virtual bool rewind(std::size_t) { return false; }
    virtual bool memoryView(const std::uint8_t**, std::size_t*, std::size_t**) {
        return false;
    }
};

class MemoryInflateInput final : public InflateInput {
public:
    MemoryInflateInput(const std::uint8_t* data, std::size_t size);

    bool readByte(std::uint8_t* value) override;
    std::size_t consumed() const override;
    bool memoryView(const std::uint8_t** data, std::size_t* size,
                    std::size_t** position) override;

private:
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t position_;
};

// Decode enough of a raw Deflate stream to produce exactly `wanted` bytes.
// The stream may remain unfinished. This is intended for lazy ZIP prefix reads.
bool inflateRawPrefix(InflateInput& input, std::size_t wanted,
                      std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);

bool inflateRawPrefix(const std::uint8_t* data, std::size_t size,
                      std::size_t wanted, std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);

// Decode a complete raw Deflate stream and require exactly `expected` output
// bytes. `dictionary` supplies an optional prior 32 KiB history, as required by
// CAB MSZIP blocks after the first block.
bool inflateRawExact(InflateInput& input, std::size_t expected,
                     const std::vector<std::uint8_t>* dictionary,
                     std::vector<std::uint8_t>* output,
                     std::string* error = nullptr);

bool inflateRawExactToBuffer(const std::uint8_t* data, std::size_t size,
                             std::size_t expected, std::uint8_t* output,
                             std::string* error = nullptr);

bool inflateRawExactToBuffer(const std::uint8_t* data, std::size_t size,
                             std::size_t expected,
                             const std::vector<std::uint8_t>* dictionary,
                             std::uint8_t* output,
                             std::string* error = nullptr);

bool inflateRawExactToBuffer(const std::uint8_t* data, std::size_t size,
                             std::size_t expected,
                             const std::uint8_t* dictionary,
                             std::size_t dictionarySize,
                             std::uint8_t* output,
                             std::string* error = nullptr);

bool inflateRawExact(const std::uint8_t* data, std::size_t size,
                     std::size_t expected,
                     const std::vector<std::uint8_t>* dictionary,
                     std::vector<std::uint8_t>* output,
                     std::string* error = nullptr);

bool inflateRawAlzObfuscatedExact(const std::uint8_t* data, std::size_t size,
                                  std::size_t expected,
                                  std::vector<std::uint8_t>* output,
                                  std::string* error = nullptr);

bool inflateRawDeflate64Exact(const std::uint8_t* data, std::size_t size,
                              std::size_t expected,
                              std::vector<std::uint8_t>* output,
                              std::string* error = nullptr);

// Decode one complete raw Deflate stream and report its compressed byte count.
bool inflateRawStream(InflateInput& input, std::size_t maximum,
                      std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);
bool inflateRawStream(InflateInput& input, std::size_t maximum,
                      const std::vector<std::uint8_t>* dictionary,
                      std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);

// Decode a complete zlib stream, verify its header and Adler-32 trailer, and
// reject output larger than `maximum`.
bool inflateZlib(const std::uint8_t* data, std::size_t size,
                 std::size_t maximum, std::vector<std::uint8_t>* output,
                 std::string* error = nullptr);

bool inflateZlib(const std::vector<std::uint8_t>& input,
                 std::size_t maximum, std::vector<std::uint8_t>* output,
                 std::string* error = nullptr);

bool inflateZlibExact(const std::uint8_t* data, std::size_t size,
                      std::size_t expected, std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);

bool inflateZlibExact(const std::vector<std::uint8_t>& input,
                      std::size_t expected, std::vector<std::uint8_t>* output,
                      std::string* error = nullptr);

bool inflateZlibStreamExact(InflateInput& input, std::size_t expected,
                            std::vector<std::uint8_t>* output,
                            std::string* error = nullptr);

// Input must be limited to inputSize bytes and support rewind for lookahead.
// The sink receives tentative bytes. Its caller must not expose them unless
// the function succeeds, including the zlib checksum and end-of-stream checks.
bool inflateZlibStreaming(InflateInput& input, std::size_t inputSize,
                          const std::function<bool(std::uint8_t)>& sink,
                          std::string* error = nullptr);

// Sink bytes are tentative until the caller validates the enclosing checksum.
bool inflateRawStreaming(InflateInput& input,
                         const std::function<bool(std::uint8_t)>& sink,
                         std::size_t* outputSize, std::size_t windowSize,
                         std::string* error = nullptr);

}  // namespace compression
}  // namespace peare
