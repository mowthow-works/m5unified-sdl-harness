#include "LittleFS.h"
#include "Preferences.h"
#include "SD.h"
#include "SPI.h"
#include "WiFi.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs_std = std::filesystem;

SPIClass SPI;
fs::SDFS SD;
fs::LittleFSFS LittleFS;
WiFiClass WiFi;

namespace {

std::string env_or_default(const char* name, const char* fallback) {
    const char* val = std::getenv(name);
    return (val && *val) ? std::string(val) : std::string(fallback);
}

fs_std::path resolve_virtual_path(const std::string& root, const char* vpath) {
    fs_std::path base(root);
    if (!vpath || !*vpath) return base;
    std::string rel(vpath);
    while (!rel.empty() && (rel.front() == '/' || rel.front() == '\\')) {
        rel.erase(rel.begin());
    }
    fs_std::path cleaned;
    for (const auto& part : fs_std::path(rel)) {
        if (part == "." || part.empty()) continue;
        if (part == "..") {
            if (!cleaned.empty()) cleaned = cleaned.parent_path();
        } else {
            cleaned /= part;
        }
    }
    return base / cleaned;
}

std::string to_virtual_string(const fs_std::path& root, const fs_std::path& full) {
    std::error_code ec;
    fs_std::path rel = fs_std::relative(full, root, ec);
    if (ec || rel.empty() || rel == ".") return "/";
    std::string s = "/" + rel.generic_string();
    return s;
}

std::string escape_pref_value(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

std::string unescape_pref_value(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) {
            const char n = in[i + 1];
            if (n == 'n') { out.push_back('\n'); ++i; continue; }
            if (n == 'r') { out.push_back('\r'); ++i; continue; }
            if (n == '\\') { out.push_back('\\'); ++i; continue; }
        }
        out.push_back(in[i]);
    }
    return out;
}

}  // namespace

namespace fs {

class FileImpl {
public:
    FileImpl(fs_std::path host_path, std::string virt_path, bool is_dir, FILE* fp)
        : host_path_(std::move(host_path)),
          virt_path_(std::move(virt_path)),
          name_(host_path_.filename().string()),
          is_dir_(is_dir),
          fp_(fp) {
        if (is_dir_) {
            load_dir_entries();
        }
    }

    ~FileImpl() {
        close();
    }

    void close() {
        if (fp_) {
            std::fclose(fp_);
            fp_ = nullptr;
        }
        closed_ = true;
    }

    bool valid() const {
        return !closed_ && (is_dir_ || fp_ != nullptr);
    }

    size_t read(uint8_t* buf, size_t size) {
        if (!fp_ || !buf || size == 0) return 0;
        return std::fread(buf, 1, size, fp_);
    }

    int read_byte() {
        if (!fp_) return -1;
        return std::fgetc(fp_);
    }

    size_t write(const uint8_t* buf, size_t size) {
        if (!fp_ || !buf || size == 0) return 0;
        return std::fwrite(buf, 1, size, fp_);
    }

    int available() {
        if (!fp_) return 0;
        const size_t total = size();
        const size_t pos = position();
        return total > pos ? static_cast<int>(total - pos) : 0;
    }

    bool seek(uint32_t pos, SeekMode mode) {
        if (!fp_) return false;
        int whence = SEEK_SET;
        if (mode == SeekCur) whence = SEEK_CUR;
        else if (mode == SeekEnd) whence = SEEK_END;
        return std::fseek(fp_, static_cast<long>(pos), whence) == 0;
    }

    size_t position() const {
        if (!fp_) return 0;
        const long pos = std::ftell(fp_);
        return pos >= 0 ? static_cast<size_t>(pos) : 0;
    }

    size_t size() const {
        if (is_dir_) return 0;
        std::error_code ec;
        const auto sz = fs_std::file_size(host_path_, ec);
        return ec ? 0 : static_cast<size_t>(sz);
    }

    const char* name() const { return name_.c_str(); }
    const char* path() const { return virt_path_.c_str(); }
    bool is_directory() const { return is_dir_; }

    File open_next_file(const char* mode) {
        if (!is_dir_ || dir_idx_ >= dir_entries_.size()) return File();
        const fs_std::path next_host = dir_entries_[dir_idx_++];
        std::error_code ec;
        const bool next_is_dir = fs_std::is_directory(next_host, ec);
        std::string next_virt = virt_path_;
        if (next_virt.empty() || next_virt.back() != '/') next_virt.push_back('/');
        next_virt += next_host.filename().string();

        if (next_is_dir) {
            return File(std::make_shared<FileImpl>(next_host, next_virt, true, nullptr));
        }
        const char* c_mode = (mode && *mode) ? mode : "rb";
        const char* stdio_mode = (std::strcmp(c_mode, "r") == 0) ? "rb" : "r+b";
        FILE* f = std::fopen(next_host.string().c_str(), stdio_mode);
        if (!f) return File();
        return File(std::make_shared<FileImpl>(next_host, next_virt, false, f));
    }

    void rewind_directory() {
        dir_idx_ = 0;
    }

    void flush() {
        if (fp_) std::fflush(fp_);
    }

private:
    void load_dir_entries() {
        dir_entries_.clear();
        dir_idx_ = 0;
        std::error_code ec;
        for (const auto& entry : fs_std::directory_iterator(host_path_, ec)) {
            dir_entries_.push_back(entry.path());
        }
        std::sort(dir_entries_.begin(), dir_entries_.end());
    }

    fs_std::path host_path_;
    std::string virt_path_;
    std::string name_;
    bool is_dir_ = false;
    bool closed_ = false;
    FILE* fp_ = nullptr;
    std::vector<fs_std::path> dir_entries_;
    size_t dir_idx_ = 0;
};

File::File(std::shared_ptr<FileImpl> impl) : impl_(std::move(impl)) {}
File::operator bool() const { return impl_ && impl_->valid(); }
size_t File::read(uint8_t* buf, size_t size) { return impl_ ? impl_->read(buf, size) : 0; }
int File::read() { return impl_ ? impl_->read_byte() : -1; }
size_t File::write(const uint8_t* buf, size_t size) { return impl_ ? impl_->write(buf, size) : 0; }
size_t File::write(uint8_t b) { return write(&b, 1); }
int File::available() { return impl_ ? impl_->available() : 0; }
bool File::seek(uint32_t pos, SeekMode mode) { return impl_ && impl_->seek(pos, mode); }
size_t File::position() const { return impl_ ? impl_->position() : 0; }
size_t File::size() const { return impl_ ? impl_->size() : 0; }
const char* File::name() const { return impl_ ? impl_->name() : ""; }
const char* File::path() const { return impl_ ? impl_->path() : ""; }
bool File::isDirectory() const { return impl_ && impl_->is_directory(); }
File File::openNextFile(const char* mode) { return impl_ ? impl_->open_next_file(mode) : File(); }
void File::rewindDirectory() { if (impl_) impl_->rewind_directory(); }
void File::flush() { if (impl_) impl_->flush(); }
void File::close() {
    if (impl_) {
        impl_->close();
        impl_.reset();
    }
}

FS::FS(std::string root_dir) : root_dir_(std::move(root_dir)) {}
void FS::setRoot(const std::string& root_dir) { root_dir_ = root_dir; }

bool FS::exists(const char* path) const {
    std::error_code ec;
    return fs_std::exists(resolve_virtual_path(root_dir_, path), ec);
}

bool FS::mkdir(const char* path) const {
    std::error_code ec;
    return fs_std::create_directories(resolve_virtual_path(root_dir_, path), ec);
}

bool FS::rmdir(const char* path) const {
    std::error_code ec;
    return fs_std::remove(resolve_virtual_path(root_dir_, path), ec);
}

bool FS::remove(const char* path) const {
    std::error_code ec;
    return fs_std::remove(resolve_virtual_path(root_dir_, path), ec);
}

bool FS::rename(const char* pathFrom, const char* pathTo) const {
    std::error_code ec;
    const auto from = resolve_virtual_path(root_dir_, pathFrom);
    const auto to = resolve_virtual_path(root_dir_, pathTo);
    fs_std::create_directories(to.parent_path(), ec);
    fs_std::rename(from, to, ec);
    return !ec;
}

File FS::open(const char* path, const char* mode, bool create) const {
    const fs_std::path target = resolve_virtual_path(root_dir_, path);
    const std::string virt = to_virtual_string(fs_std::path(root_dir_), target);
    std::error_code ec;
    if (fs_std::is_directory(target, ec)) {
        return File(std::make_shared<FileImpl>(target, virt, true, nullptr));
    }

    const std::string m = (mode && *mode) ? std::string(mode) : std::string("r");
    const char* stdio_mode = "rb";
    if (m == "w" || m == "wb") {
        stdio_mode = "w+b";
        create = true;
    } else if (m == "a" || m == "ab") {
        stdio_mode = "a+b";
        create = true;
    } else if (m == "r+" || m == "r+b") {
        stdio_mode = "r+b";
    }

    if (create) {
        fs_std::create_directories(target.parent_path(), ec);
    }
    FILE* fp = std::fopen(target.string().c_str(), stdio_mode);
    if (!fp) return File();
    return File(std::make_shared<FileImpl>(target, virt, false, fp));
}

uint64_t FS::totalBytes() const {
    return 16ULL * 1024ULL * 1024ULL;
}

uint64_t FS::usedBytes() const {
    uint64_t total = 0;
    std::error_code ec;
    if (!fs_std::exists(root_dir_, ec)) return 0;
    for (const auto& entry : fs_std::recursive_directory_iterator(root_dir_, ec)) {
        if (entry.is_regular_file(ec)) {
            total += entry.file_size(ec);
        }
    }
    return total;
}

SDFS::SDFS() : FS(env_or_default("M5_SDL_SD_ROOT", "./sdcard")) {}

bool SDFS::begin(uint8_t ssPin, SPIClass& spi, uint32_t frequency,
                 const char* mountpoint, uint8_t max_files, bool format_if_empty) {
    (void)ssPin; (void)spi; (void)frequency; (void)mountpoint; (void)max_files; (void)format_if_empty;
    setRoot(env_or_default("M5_SDL_SD_ROOT", "./sdcard"));
    std::error_code ec;
    fs_std::create_directories(root(), ec);
    mounted_ = !ec;
    return mounted_;
}

void SDFS::end() {
    mounted_ = false;
}

LittleFSFS::LittleFSFS() : FS(env_or_default("M5_SDL_FLASH_ROOT", "./flash")) {}

bool LittleFSFS::begin(bool formatOnFail, const char* basePath,
                       uint8_t maxOpenFiles, const char* partitionLabel) {
    (void)formatOnFail; (void)basePath; (void)maxOpenFiles; (void)partitionLabel;
    setRoot(env_or_default("M5_SDL_FLASH_ROOT", "./flash"));
    std::error_code ec;
    fs_std::create_directories(root(), ec);
    mounted_ = !ec;
    return mounted_;
}

void LittleFSFS::end() {
    mounted_ = false;
}

}  // namespace fs

Preferences::~Preferences() {
    end();
}

std::string Preferences::make_key(const char* key) const {
    return ns_ + "." + (key ? key : "");
}

void Preferences::load() {
    entries_.clear();
    std::ifstream ifs(file_path_);
    if (!ifs.is_open()) return;
    std::string line;
    while (std::getline(ifs, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        entries_[line.substr(0, eq)] = unescape_pref_value(line.substr(eq + 1));
    }
}

bool Preferences::save() const {
    std::error_code ec;
    const fs_std::path p(file_path_);
    if (!p.parent_path().empty()) {
        fs_std::create_directories(p.parent_path(), ec);
    }
    std::ofstream ofs(file_path_, std::ios::trunc);
    if (!ofs.is_open()) return false;
    for (const auto& kv : entries_) {
        ofs << kv.first << "=" << escape_pref_value(kv.second) << "\n";
    }
    return ofs.good();
}

bool Preferences::begin(const char* name, bool readOnly, const char* partition_label) {
    (void)partition_label;
    if (!name || !*name) return false;
    ns_ = name;
    read_only_ = readOnly;
    file_path_ = env_or_default("M5_SDL_PREFS_PATH", "./prefs.ini");
    load();
    opened_ = true;
    return true;
}

void Preferences::end() {
    if (opened_ && !read_only_) {
        save();
    }
    opened_ = false;
}

bool Preferences::clear() {
    if (!opened_ || read_only_) return false;
    const std::string prefix = ns_ + ".";
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->first.rfind(prefix, 0) == 0) {
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
    return save();
}

bool Preferences::remove(const char* key) {
    if (!opened_ || read_only_ || !key) return false;
    const bool removed = entries_.erase(make_key(key)) > 0;
    return save() && removed;
}

bool Preferences::isKey(const char* key) const {
    if (!opened_ || !key) return false;
    return entries_.find(make_key(key)) != entries_.end();
}

bool Preferences::putBool(const char* key, bool value) {
    if (!opened_ || read_only_ || !key) return false;
    entries_[make_key(key)] = value ? "1" : "0";
    return save();
}

bool Preferences::getBool(const char* key, bool defaultValue) const {
    if (!opened_ || !key) return defaultValue;
    auto it = entries_.find(make_key(key));
    if (it == entries_.end()) return defaultValue;
    return it->second == "1" || it->second == "true";
}

size_t Preferences::putChar(const char* key, int8_t value) {
    return putInt(key, static_cast<int32_t>(value));
}

int8_t Preferences::getChar(const char* key, int8_t defaultValue) const {
    return static_cast<int8_t>(getInt(key, static_cast<int32_t>(defaultValue)));
}

size_t Preferences::putUChar(const char* key, uint8_t value) {
    return putUInt(key, static_cast<uint32_t>(value));
}

uint8_t Preferences::getUChar(const char* key, uint8_t defaultValue) const {
    return static_cast<uint8_t>(getUInt(key, static_cast<uint32_t>(defaultValue)));
}

size_t Preferences::putInt(const char* key, int32_t value) {
    if (!opened_ || read_only_ || !key) return 0;
    entries_[make_key(key)] = std::to_string(value);
    return save() ? sizeof(int32_t) : 0;
}

int32_t Preferences::getInt(const char* key, int32_t defaultValue) const {
    if (!opened_ || !key) return defaultValue;
    auto it = entries_.find(make_key(key));
    if (it == entries_.end()) return defaultValue;
    return static_cast<int32_t>(std::strtol(it->second.c_str(), nullptr, 10));
}

size_t Preferences::putUInt(const char* key, uint32_t value) {
    if (!opened_ || read_only_ || !key) return 0;
    entries_[make_key(key)] = std::to_string(value);
    return save() ? sizeof(uint32_t) : 0;
}

uint32_t Preferences::getUInt(const char* key, uint32_t defaultValue) const {
    if (!opened_ || !key) return defaultValue;
    auto it = entries_.find(make_key(key));
    if (it == entries_.end()) return defaultValue;
    return static_cast<uint32_t>(std::strtoul(it->second.c_str(), nullptr, 10));
}

size_t Preferences::putString(const char* key, const char* value) {
    if (!opened_ || read_only_ || !key || !value) return 0;
    entries_[make_key(key)] = value;
    return save() ? std::strlen(value) : 0;
}

size_t Preferences::putString(const char* key, const String& value) {
    return putString(key, value.c_str());
}

String Preferences::getString(const char* key, const String& defaultValue) const {
    if (!opened_ || !key) return defaultValue;
    auto it = entries_.find(make_key(key));
    if (it == entries_.end()) return defaultValue;
    return String(it->second);
}
