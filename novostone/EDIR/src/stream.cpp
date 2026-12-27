#include <edir/stream.hpp>

#include <limits>
#include <stdexcept>
#include <utility>

namespace edir {
namespace {
bool fits_offset(std::uint64_t start,std::size_t n) noexcept {
    return n<=std::numeric_limits<std::uint64_t>::max()-start;
}
void check_capacity(const Codec& codec,std::size_t capacity) {
    if(capacity<codec.profile().max_bytes || capacity>Bytes{}.max_size())
        throw std::invalid_argument("stream buffer must hold one maximum-size instruction");
}
StreamAppend failure(Status status,std::uint64_t offset,std::string message) {
    StreamAppend out;
    out.offset=offset;out.result.status=status;out.result.message=std::move(message);
    return out;
}
Status replace_context(Codec& codec,Context context) {
    // Rebuild transactionally; a bad context leaves the existing codec intact.
    try {
        Codec next(codec.profile(),std::move(context));
        codec=std::move(next);
        return Status::ok;
    } catch(const std::invalid_argument&) {
        return Status::bad_profile;
    }
}
}
StreamDecoder::StreamDecoder(Codec codec,std::size_t max_buffer,std::uint64_t initial_offset)
    :codec_(std::move(codec)),max_buffer_(max_buffer),offset_(initial_offset) {
    check_capacity(codec_,max_buffer_);
}
Status StreamDecoder::feed(std::span<const std::uint8_t> bytes) {
    if(finished_)return Status::invalid;
    if(bytes.size()>max_buffer_-buffered() ||
       !fits_offset(offset_,buffered()+bytes.size()))return Status::limit;
    if(bytes.empty())return Status::ok;
    auto token=std::make_shared<const unsigned char>(0);
    if(bytes.size()>max_buffer_-pending_.size()) {
        // Compact consumed bytes without exposing aliases into the queue.
        // Build a replacement first so allocation failure cannot alter state.
        Bytes next(pending_.begin()+head_,pending_.end());
        next.insert(next.end(),bytes.begin(),bytes.end());
        pending_.swap(next);head_=0;
    } else {
        pending_.insert(pending_.end(),bytes.begin(),bytes.end());
    }
    token_=std::move(token);
    return Status::ok;
}
StreamPeek StreamDecoder::peek() const {
    StreamPeek out;
    out.token_=token_;out.offset_=offset_;out.finished_=finished_;
    if(!buffered()) {
        out.end_=finished_;
        out.result_.status=Status::need_more;
        out.result_.required=finished_?0:1;
        out.result_.message=finished_?"end of stream":"no buffered input";
        return out;
    }
    out.result_=codec_.decode(std::span<const std::uint8_t>(pending_).subspan(head_));
    out.truncated_=finished_ && out.result_.status==Status::need_more;
    return out;
}
Status StreamDecoder::consume(const StreamPeek& observation) {
    if(observation.token_!=token_ || observation.finished_!=finished_ ||
       observation.offset_!=offset_)return Status::not_found;
    if(!observation.result_)return observation.result_.status;
    const auto n=observation.result_.consumed;
    if(!n || n>buffered())return Status::invalid;
    return discard(n);
}
Status StreamDecoder::discard(std::size_t n) {
    if(n>buffered())return Status::bad_operands;
    if(!n)return Status::ok;
    if(!fits_offset(offset_,n))return Status::limit;
    auto token=std::make_shared<const unsigned char>(0);
    head_+=n;offset_+=n;
    if(head_==pending_.size()) {pending_.clear();head_=0;}
    token_=std::move(token);
    return Status::ok;
}
Status StreamDecoder::set_context(Context context) {
    if(finished_ || buffered())return Status::invalid;
    auto token=std::make_shared<const unsigned char>(0);
    auto status=replace_context(codec_,std::move(context));
    if(status==Status::ok)token_=std::move(token);
    return status;
}
StreamEncoder::StreamEncoder(Codec codec,std::size_t max_buffer,std::uint64_t initial_offset)
    :codec_(std::move(codec)),max_buffer_(max_buffer),offset_(initial_offset) {
    check_capacity(codec_,max_buffer_);
}
StreamAppend StreamEncoder::commit(EncodeResult encoded) {
    if(finished_)return failure(Status::invalid,offset_,"output stream is finished");
    if(!encoded)return {std::move(encoded),offset_};
    if(encoded.bytes.empty() || !encoded.fixups.empty())
        return failure(Status::bad_operands,offset_,"output requires concrete nonempty bytes");
    if(encoded.bytes.size()>max_buffer_-pending_.size() ||
       !fits_offset(offset_,encoded.bytes.size()))
        return failure(Status::limit,offset_,"output exceeds stream buffer or offset limit");
    auto start=offset_;
    pending_.insert(pending_.end(),encoded.bytes.begin(),encoded.bytes.end());
    offset_+=encoded.bytes.size();
    return {std::move(encoded),start};
}
StreamAppend StreamEncoder::append_form(std::string_view id,std::span<const std::uint64_t> operands) {
    if(finished_)return failure(Status::invalid,offset_,"output stream is finished");
    return commit(codec_.encode(id,operands));
}
StreamAppend StreamEncoder::append_mnemonic(std::string_view mnemonic,std::span<const std::uint64_t> operands) {
    if(finished_)return failure(Status::invalid,offset_,"output stream is finished");
    return commit(codec_.encode_mnemonic(mnemonic,operands));
}
StreamAppend StreamEncoder::append_canonical(const DecodeResult& decoded) {
    if(finished_)return failure(Status::invalid,offset_,"output stream is finished");
    auto checked=codec_.encode_exact(decoded);
    if(!checked)return {std::move(checked),offset_};
    return commit(codec_.encode(decoded.form_id,decoded.operands));
}
StreamAppend StreamEncoder::append_exact(const DecodeResult& decoded) {
    return append_exact_sequence(std::span<const DecodeResult>(&decoded,1));
}
StreamAppend StreamEncoder::append_exact_sequence(std::span<const DecodeResult> decoded) {
    if(finished_)return failure(Status::invalid,offset_,"output stream is finished");
    if(decoded.empty())return failure(Status::bad_operands,offset_,"empty instruction sequence");
    EncodeResult result;
    result.status=Status::ok;
    if(decoded.size()==1)result.form_id=decoded.front().form_id;
    // Limit both aggregate bytes and work before allocating the output.
    std::size_t total=0;
    const auto capacity=max_buffer_-pending_.size();
    for(const auto& record:decoded) {
        if(record.original.empty())return failure(Status::bad_operands,offset_,"empty instruction record");
        if(record.original.size()>capacity-total)
            return failure(Status::limit,offset_,"sequence exceeds output capacity");
        total+=record.original.size();
    }
    if(!fits_offset(offset_,total))
        return failure(Status::limit,offset_,"sequence exceeds absolute offset limit");
    result.bytes.reserve(total);
    for(const auto& record:decoded) {
        auto checked=codec_.encode_exact(record);
        if(!checked)return {std::move(checked),offset_};
        result.bytes.insert(result.bytes.end(),checked.bytes.begin(),checked.bytes.end());
    }
    // Replay the actual output sequence; evidence from a separate input
    // stream cannot authorize an encoding without matching future bytes.
    std::size_t cursor=0;
    for(const auto& record:decoded) {
        auto actual=codec_.decode(std::span<const std::uint8_t>(result.bytes).subspan(cursor));
        if(!actual || actual.form_id!=record.form_id ||
           actual.operands!=record.operands || actual.original!=record.original ||
           actual.lookahead!=record.lookahead || actual.consumed!=record.consumed)
            return failure(Status::bad_operands,offset_,"exact sequence does not reproduce recorded decode boundaries");
        cursor+=actual.consumed;
    }
    return commit(std::move(result));
}
Status StreamEncoder::set_context(Context context) {
    if(finished_ || buffered())return Status::invalid;
    return replace_context(codec_,std::move(context));
}
Bytes StreamEncoder::take() noexcept {
    Bytes out;
    out.swap(pending_);
    return out;
}
} // namespace edir
