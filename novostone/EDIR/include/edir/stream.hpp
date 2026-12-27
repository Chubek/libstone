#ifndef NOVOSTONE_EDIR_STREAM_HPP
#define NOVOSTONE_EDIR_STREAM_HPP
#include <edir/codec.hpp>

namespace edir {
// Owning observation. Only its originating decoder can consume it, and
// only while that decoder's input, context and position are unchanged.
class StreamPeek {
    friend class StreamDecoder;
    DecodeResult result_;
    std::shared_ptr<const unsigned char> token_;
    std::uint64_t offset_=0;
    bool finished_=false,end_=false,truncated_=false;
public:
    const DecodeResult& result() const noexcept {return result_;}
    std::uint64_t offset() const noexcept {return offset_;}
    bool end_of_stream() const noexcept {return end_;}
    bool truncated() const noexcept {return truncated_;}
};

// Single-writer session: externally synchronize concurrent operations.
// Feed is all-or-nothing. The pending-byte limit is independent of the
// profile's individual instruction length limit.
class StreamDecoder {
    Codec codec_;
    Bytes pending_;
    std::size_t head_=0,max_buffer_;
    std::uint64_t offset_;
    bool finished_=false;
    std::shared_ptr<const unsigned char> token_=std::make_shared<const unsigned char>(0);
public:
    explicit StreamDecoder(Codec codec,std::size_t max_buffer=65536,
                           std::uint64_t initial_offset=0);
    StreamDecoder(const StreamDecoder&)=delete;
    StreamDecoder& operator=(const StreamDecoder&)=delete;
    StreamDecoder(StreamDecoder&&)=delete;
    StreamDecoder& operator=(StreamDecoder&&)=delete;

    Status feed(std::span<const std::uint8_t>);
    void finish() noexcept {finished_=true;}
    StreamPeek peek() const;
    Status consume(const StreamPeek&);
    // Explicit recovery: discard exactly n bytes without decoding them.
    Status discard(std::size_t n);
    // A context change is permitted only with no buffered input, before EOF.
    Status set_context(Context);

    const Codec& codec() const noexcept {return codec_;}
    std::uint64_t offset() const noexcept {return offset_;}
    std::size_t buffered() const noexcept {return pending_.size()-head_;}
    std::size_t max_buffer() const noexcept {return max_buffer_;}
    bool finished() const noexcept {return finished_;}
    Bytes snapshot() const {return Bytes(pending_.begin()+head_,pending_.end());}
};

struct StreamAppend {
    EncodeResult result;
    std::uint64_t offset=0;
    explicit operator bool() const noexcept {return bool(result);}
};

// Concrete byte output only; symbolic fixups must be resolved separately.
// All failed appends leave the queue, context and absolute offset unchanged.
class StreamEncoder {
    Codec codec_;
    Bytes pending_;
    std::size_t max_buffer_;
    std::uint64_t offset_;
    bool finished_=false;
    StreamAppend commit(EncodeResult);
public:
    explicit StreamEncoder(Codec codec,std::size_t max_buffer=65536,
                           std::uint64_t initial_offset=0);
    StreamEncoder(const StreamEncoder&)=delete;
    StreamEncoder& operator=(const StreamEncoder&)=delete;
    StreamEncoder(StreamEncoder&&)=delete;
    StreamEncoder& operator=(StreamEncoder&&)=delete;

    StreamAppend append_form(std::string_view,std::span<const std::uint64_t>);
    StreamAppend append_mnemonic(std::string_view,std::span<const std::uint64_t>);
    // Preserve form identity but use its ordinary canonical encoding.
    StreamAppend append_canonical(const DecodeResult&);
    StreamAppend append_exact(const DecodeResult&);
    // A short form requiring lookahead can only be emitted in a complete
    // sequence whose subsequent records supply precisely that evidence.
    StreamAppend append_exact_sequence(std::span<const DecodeResult>);
    void finish() noexcept {finished_=true;}
    Status set_context(Context);

    const Codec& codec() const noexcept {return codec_;}
    std::uint64_t offset() const noexcept {return offset_;}
    std::size_t buffered() const noexcept {return pending_.size();}
    std::size_t max_buffer() const noexcept {return max_buffer_;}
    bool finished() const noexcept {return finished_;}
    Bytes snapshot() const {return pending_;}
    Bytes take() noexcept;
};
} // namespace edir
#endif
