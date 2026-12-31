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
    if (width_ == 0) {
        stream_->write(bytes);
        std::size_t nl = bytes.find_last_of('\n');
        column_ = nl == std::string_view::npos ? column_ + bytes.size() : bytes.size() - nl - 1;
        return;
    }
    // WIDTH #n: a line that reaches the width is continued on the next.
    std::string out;
    for (char c : bytes) {
        if (c == '\n') {
            out += c;
            column_ = 0;
            continue;
        }
        if (column_ >= width_) {
            out += '\n';
            column_ = 0;
        }
        out += c;
        ++column_;
    }
    stream_->write(out);
}

void OpenFile::set_width(std::int64_t width) {
    if (width < 0 || width > 255) raise(5);
    width_ = width == 255 ? 0 : static_cast<std::size_t>(width);  // 255: unlimited, as in QuickBASIC
}

std::int64_t OpenFile::mode_code() const {
    switch (mode_) {
        case FileMode::Input: return 1;
        case FileMode::Output: return 2;
        case FileMode::Random: return 4;
        case FileMode::Append: return 8;
        case FileMode::Binary: return 32;
    }
    return 0;
}

void OpenFile::lock(bool exclusive) {
    if (!stream_->lock(exclusive)) raise(70);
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

void FileTable::open(const std::string& path, FileMode mode, std::int64_t number, std::int64_t record_length,
                     FileAccess access, FileLock lock) {
    if (number < 1 || number > 255) raise(52);
    if (files_.contains(number)) raise(55);
    if (record_length == -1) record_length = mode == FileMode::Random ? 128 : 512;
    if (record_length < 1 || record_length > 32767) raise(59);
    if (path.empty()) raise(64);
    if (access != FileAccess::Default && mode != FileMode::Random && mode != FileMode::Binary) {
        // INPUT reads and OUTPUT/APPEND write anyway; a contradicting ACCESS is an error.
        bool reads = mode == FileMode::Input;
        if ((reads && access == FileAccess::Write) || (!reads && access == FileAccess::Read)) raise(75);
    }
    auto file = std::make_unique<OpenFile>(opener_(path, mode, access), mode, record_length);
    // LOCK READ, WRITE, READ WRITE keep other processes out (an exclusive
    // advisory lock); SHARED and the default take none.
    if (lock == FileLock::Read || lock == FileLock::Write || lock == FileLock::ReadWrite) file->lock(true);
    files_.emplace(number, std::move(file));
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

// ------------------------------------------------------------ FILES

FilesSpec files_spec(std::string_view spec) {
    if (spec.empty()) return {".", "*"};
    std::size_t slash = spec.find_last_of("/\\");
    if (slash == std::string_view::npos) return {".", std::string(spec)};
    std::string directory(spec.substr(0, slash));
    if (directory.empty()) directory = "/";
    std::string pattern(spec.substr(slash + 1));
    if (pattern.empty()) pattern = "*";
    return {std::move(directory), std::move(pattern)};
}

bool wildcard_match(std::string_view pattern, std::string_view name) {
    // Iterative matching with backtracking to the last '*'.
    std::size_t p = 0, n = 0, star = std::string_view::npos, mark = 0;
    auto same = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) {
            ++p;
            ++n;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            mark = n;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            n = ++mark;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

std::string files_listing(std::string_view directory, std::vector<DirEntry> entries, std::string_view pattern) {
    std::erase_if(entries, [&](const DirEntry& e) {
        return e.name == "." || e.name == ".." || !wildcard_match(pattern, e.name);
    });
    if (entries.empty()) raise(53);
    std::ranges::sort(entries, {}, &DirEntry::name);
    std::string out(directory);
    out += '\n';
    constexpr std::size_t zone = 18, width = 80;
    std::size_t column = 0;
    for (const auto& e : entries) {
        std::string name = e.name + (e.directory ? "/" : "");
        std::size_t cells = std::max<std::size_t>(1, (name.size() + 1 + zone - 1) / zone) * zone;
        if (column > 0 && column + cells > width) {
            out += '\n';
            column = 0;
        }
        out += name;
        out.append(cells - name.size(), ' ');
        column += cells;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    out += '\n';
    return out;
}

}  // namespace pasic::runtime
