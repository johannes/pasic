// File numbers, sequential and random-access files (OPEN, CLOSE, PRINT #,
// INPUT #, LINE INPUT #, FIELD, GET, PUT, EOF, LOF). The host opens the
// underlying streams.

module;
export module pasic.runtime:files;

import std;

import :core;

export namespace pasic::runtime {

class Stream {
public:
    virtual ~Stream() = default;
    virtual std::size_t read(char* buf, std::size_t n) = 0;
    virtual void write(std::string_view bytes) = 0;
    virtual void seek(std::int64_t pos) = 0;
    virtual std::int64_t tell() = 0;
    virtual std::int64_t size() = 0;
};

enum class FileMode { Input, Output, Append, Random, Binary };  // as ast::OpenStmt::Mode

// Opens `path`; throws BasicError (53 file not found, 64 bad name, ...).
using StreamOpener = std::function<std::unique_ptr<Stream>(const std::string& path, FileMode mode)>;

class OpenFile final : public TextOutput {
public:
    OpenFile(std::unique_ptr<Stream> stream, FileMode mode, std::int64_t record_length);

    FileMode mode() const { return mode_; }

    // TextOutput (PRINT #, WRITE #)
    void write(std::string_view bytes) override;
    std::size_t column() const override { return column_; }

    // Sequential input.
    int peek();
    int get();
    std::string line();  // LINE INPUT #; error 62 at end
    bool eof();
    std::int64_t lof() { return stream_->size(); }

    // Random access.
    std::string& buffer() { return buffer_; }
    std::int64_t record_length() const { return record_length_; }
    void get_record(std::int64_t record);  // -1: next
    void put_record(std::int64_t record);

    // GET/PUT with a variable. RANDOM: `pos` is the record (-1: next) and
    // the bytes are the start of the record; BINARY: `pos` is the byte
    // position (1-based, -1: current). Reading past the end gives NULs.
    std::string get_bytes(std::int64_t pos, std::int64_t count);
    void put_bytes(std::int64_t pos, std::string_view bytes);
    // INPUT$(n, #file): the next `count` characters; error 62 at the end.
    std::string read_chars(std::int64_t count);

    // SEEK #file, pos / SEEK(file) / LOC(file): records for RANDOM files,
    // bytes (1-based) otherwise.
    void seek(std::int64_t pos);
    std::int64_t position();
    std::int64_t loc();

private:
    void fill();
    std::int64_t byte_position();  // stream position, minus unread read-ahead
    std::unique_ptr<Stream> stream_;
    FileMode mode_;
    std::int64_t record_length_;
    std::size_t column_ = 0;
    std::string buffer_;      // random-access record buffer
    std::int64_t next_record_ = 1;
    std::string in_;          // sequential read-ahead
    std::size_t in_pos_ = 0;
    bool at_end_ = false;
};

class FileTable {
public:
    explicit FileTable(StreamOpener opener) : opener_(std::move(opener)) {}

    void open(const std::string& path, FileMode mode, std::int64_t number, std::int64_t record_length);
    void close(std::int64_t number);  // 0: all
    OpenFile& get(std::int64_t number);  // error 52 if not open
    std::int64_t free_file() const;
    bool is_open(std::int64_t number) const { return files_.contains(number); }

private:
    StreamOpener opener_;
    std::map<std::int64_t, std::unique_ptr<OpenFile>> files_;
};

}  // namespace pasic::runtime
