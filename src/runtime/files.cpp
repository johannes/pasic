module;
module pasic.runtime;

import std;

import :files;

namespace pasic::runtime {

OpenFile::OpenFile(std::unique_ptr<Stream> stream, FileMode mode, std::int64_t record_length)
    : stream_(std::move(stream)), mode_(mode), record_length_(record_length) {
    if (mode_ == FileMode::Random) buffer_.assign(static_cast<std::size_t>(record_length_), '\0');
    if (mode_ == FileMode::Append) stream_->seek(stream_->size());
}

void OpenFile::write(std::string_view bytes) {
    if (mode_ != FileMode::Output && mode_ != FileMode::Append) raise(54);
    // Lines end with LF (the host convention), not DOS CR LF.
    stream_->write(bytes);
    std::size_t nl = bytes.find_last_of('\n');
    column_ = nl == std::string_view::npos ? column_ + bytes.size() : bytes.size() - nl - 1;
}

void OpenFile::fill() {
    if (in_pos_ < in_.size() || at_end_) return;
    char buf[8192];
    std::size_t n = stream_->read(buf, sizeof buf);
    if (n == 0) {
        at_end_ = true;
        return;
    }
    in_.assign(buf, n);
    in_pos_ = 0;
}

int OpenFile::peek() {
    if (mode_ != FileMode::Input) raise(54);
    fill();
    if (in_pos_ >= in_.size()) return -1;
    int c = static_cast<unsigned char>(in_[in_pos_]);
    return c == 0x1A ? -1 : c;  // Ctrl-Z ends DOS text files
}

int OpenFile::get() {
    int c = peek();
    if (c != -1) ++in_pos_;
    return c;
}

std::string OpenFile::line() {
    if (peek() == -1) raise(62);
    std::string out;
    int c;
    while ((c = get()) != -1 && c != '\n') out += static_cast<char>(c);
    if (!out.empty() && out.back() == '\r') out.pop_back();
    return out;
}

bool OpenFile::eof() {
    switch (mode_) {
        case FileMode::Input: return peek() == -1;
        case FileMode::Random:
        case FileMode::Binary: return stream_->tell() >= stream_->size();
        default: raise(54);
    }
}

void OpenFile::get_record(std::int64_t record) {
    if (mode_ != FileMode::Random) raise(54);
    if (record == -1) record = next_record_;
    if (record < 1) raise(63);
    stream_->seek((record - 1) * record_length_);
    std::size_t n = stream_->read(buffer_.data(), buffer_.size());
    for (std::size_t i = n; i < buffer_.size(); ++i) buffer_[i] = '\0';
    next_record_ = record + 1;
}

void OpenFile::put_record(std::int64_t record) {
    if (mode_ != FileMode::Random) raise(54);
    if (record == -1) record = next_record_;
    if (record < 1) raise(63);
    std::int64_t pos = (record - 1) * record_length_;
    std::int64_t size = stream_->size();
    if (pos > size) {
        // Extend the file with zero records.
        stream_->seek(size);
        stream_->write(std::string(static_cast<std::size_t>(pos - size), '\0'));
    }
    stream_->seek(pos);
    stream_->write(buffer_);
    next_record_ = record + 1;
}

std::int64_t OpenFile::byte_position() {
    return stream_->tell() - static_cast<std::int64_t>(in_.size() - in_pos_);
}

std::string OpenFile::get_bytes(std::int64_t pos, std::int64_t count) {
    if (count < 0) raise(5);
    if (mode_ == FileMode::Random) {
        if (count > record_length_) raise(59);
        get_record(pos);
        return buffer_.substr(0, static_cast<std::size_t>(count));
    }
    if (mode_ != FileMode::Binary) raise(54);
    if (pos != -1) {
        if (pos < 1) raise(63);
        stream_->seek(pos - 1);
    }
    std::string out(static_cast<std::size_t>(count), '\0');
    std::size_t done = 0;
    while (done < out.size()) {
        std::size_t n = stream_->read(out.data() + done, out.size() - done);
        if (n == 0) break;
        done += n;
    }
    return out;
}

void OpenFile::put_bytes(std::int64_t pos, std::string_view bytes) {
    if (mode_ == FileMode::Random) {
        if (static_cast<std::int64_t>(bytes.size()) > record_length_) raise(59);
        buffer_.replace(0, bytes.size(), bytes);
        put_record(pos);
        return;
    }
    if (mode_ != FileMode::Binary) raise(54);
    if (pos != -1) {
        if (pos < 1) raise(63);
        std::int64_t size = stream_->size();
        if (pos - 1 > size) {
            stream_->seek(size);
            stream_->write(std::string(static_cast<std::size_t>(pos - 1 - size), '\0'));
        }
        stream_->seek(pos - 1);
    }
    stream_->write(bytes);
}

std::string OpenFile::read_chars(std::int64_t count) {
    if (count < 0) raise(5);
    std::string out;
    if (mode_ == FileMode::Binary) {
        // Unlike GET, INPUT$ fails instead of padding at the end of the file.
        if (stream_->tell() + count > stream_->size()) raise(62);
        return get_bytes(-1, count);
    }
    if (mode_ != FileMode::Input) raise(54);
    for (std::int64_t i = 0; i < count; ++i) {
        int c = get();
        if (c == -1) raise(62);
        out += static_cast<char>(c);
    }
    return out;
}

void OpenFile::seek(std::int64_t pos) {
    if (pos < 1) raise(63);
    if (mode_ == FileMode::Random) {
        next_record_ = pos;
        return;
    }
    in_.clear();
    in_pos_ = 0;
    at_end_ = false;
    stream_->seek(pos - 1);
}

std::int64_t OpenFile::position() {
    if (mode_ == FileMode::Random) return next_record_;
    return byte_position() + 1;
}

std::int64_t OpenFile::loc() {
    switch (mode_) {
        case FileMode::Random: return next_record_ - 1;
        case FileMode::Binary: return byte_position();
        default: return byte_position() / 128;  // QuickBASIC: 128-byte blocks
    }
}

void FileTable::open(const std::string& path, FileMode mode, std::int64_t number, std::int64_t record_length) {
    if (number < 1 || number > 255) raise(52);
    if (files_.contains(number)) raise(55);
    if (record_length == -1) record_length = mode == FileMode::Random ? 128 : 512;
    if (record_length < 1 || record_length > 32767) raise(59);
    if (path.empty()) raise(64);
    files_.emplace(number, std::make_unique<OpenFile>(opener_(path, mode), mode, record_length));
}

void FileTable::close(std::int64_t number) {
    if (number == 0) {
        files_.clear();
        return;
    }
    if (number < 0 || number > 255) raise(52);
    files_.erase(number);
}

OpenFile& FileTable::get(std::int64_t number) {
    auto it = files_.find(number);
    if (it == files_.end()) raise(52);
    return *it->second;
}

std::int64_t FileTable::free_file() const {
    for (std::int64_t n = 1; n <= 255; ++n) {
        if (!files_.contains(n)) return n;
    }
    raise(67);
}

}  // namespace pasic::runtime
