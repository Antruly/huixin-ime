#include "typo_fix.h"

#include "platform.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace huixin {

namespace {

bool cleanField(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    for (const char ch : value) {
        if (ch == '\t' || ch == '\n' || ch == '\r') {
            return false;
        }
    }
    return true;
}

bool parseCount(std::string_view text, std::size_t &out) {
    if (text.empty()) {
        return false;
    }
    std::size_t value = 0;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc() || result.ptr != end || value == 0) {
        return false;
    }
    out = value;
    return true;
}

std::vector<std::string_view> splitTabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

} // namespace

std::string defaultTypoFixPath(std::string_view dataRoot) {
    const std::string root =
        dataRoot.empty() ? platform::dataDir() : std::string(dataRoot);
    if (root.empty()) {
        return {};
    }
    return (std::filesystem::path(root) / "learning" / "typo-fix.tsv")
        .string();
}

TypoFixStore::TypoFixStore(std::string path) : path_(std::move(path)) {
    if (path_.empty()) {
        return;
    }
    load();
    writer_ = std::thread([this] { writeLoop(); });
}

TypoFixStore::~TypoFixStore() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();
    if (writer_.joinable()) {
        writer_.join();
    }
}

std::string TypoFixStore::entryKey(std::string_view wrongKeys,
                                   std::string_view rightKeys,
                                   std::string_view rightText) {
    std::string key;
    key.reserve(wrongKeys.size() + rightKeys.size() + rightText.size() + 2);
    key.append(wrongKeys);
    key.push_back('\t');
    key.append(rightKeys);
    key.push_back('\t');
    key.append(rightText);
    return key;
}

bool TypoFixStore::load() {
    if (path_.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path_, ec) || ec) {
        return false;
    }
    std::ifstream input(path_);
    if (!input) {
        return false;
    }
    std::unordered_map<std::string, TypoFixEntry> loaded;
    std::size_t bad = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabs(line);
        std::size_t count = 0;
        if (fields.size() != 4 || !cleanField(fields[0]) ||
            !cleanField(fields[1]) || !cleanField(fields[2]) ||
            fields[0] == fields[1] || !parseCount(fields[3], count) ||
            (validator_ && !validator_(fields[0], fields[2]))) {
            ++bad;
            continue;
        }
        const std::string key =
            entryKey(fields[0], fields[1], fields[2]);
        auto [iter, fresh] = loaded.try_emplace(key);
        TypoFixEntry &entry = iter->second;
        if (fresh) {
            entry.wrongKeys = std::string(fields[0]);
            entry.rightKeys = std::string(fields[1]);
            entry.rightText = std::string(fields[2]);
        }
        entry.count += count;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    entries_ = std::move(loaded);
    badLines_ = bad;
    dirty_ = false;
    return true;
}

void TypoFixStore::record(std::string_view wrongKeys,
                          std::string_view rightKeys,
                          std::string_view rightText) {
    if (!cleanField(wrongKeys) || !cleanField(rightKeys) ||
        !cleanField(rightText) || wrongKeys == rightKeys) {
        return;
    }
    // 硬约束：错串与正确词的简拼必须一致，不一致的纠正对不学、不写。
    if (validator_ && !validator_(wrongKeys, rightText)) {
        return;
    }
    const std::string key = entryKey(wrongKeys, rightKeys, rightText);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto [iter, fresh] = entries_.try_emplace(key);
        TypoFixEntry &entry = iter->second;
        if (fresh) {
            entry.wrongKeys = std::string(wrongKeys);
            entry.rightKeys = std::string(rightKeys);
            entry.rightText = std::string(rightText);
        }
        ++entry.count;
        dirty_ = true;
    }
    if (path_.empty()) {
        return;
    }
    cv_.notify_all();
}

std::vector<TypoFixEntry>
TypoFixStore::entriesFor(std::string_view wrongKeys,
                         std::size_t threshold) const {
    std::vector<TypoFixEntry> out;
    if (threshold == 0) {
        return out;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto &[key, entry] : entries_) {
        (void)key;
        if (entry.wrongKeys == wrongKeys && entry.count >= threshold) {
            out.push_back(entry);
        }
    }
    std::sort(out.begin(), out.end(),
              [](const TypoFixEntry &left, const TypoFixEntry &right) {
                  if (left.count != right.count) {
                      return left.count > right.count;
                  }
                  if (left.rightText != right.rightText) {
                      return left.rightText < right.rightText;
                  }
                  return left.rightKeys < right.rightKeys;
              });
    return out;
}

bool TypoFixStore::hasEntriesFor(std::string_view wrongKeys,
                                 std::size_t threshold) const {
    if (threshold == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto &[key, entry] : entries_) {
        (void)key;
        if (entry.wrongKeys == wrongKeys && entry.count >= threshold) {
            return true;
        }
    }
    return false;
}

std::size_t TypoFixStore::countOf(std::string_view wrongKeys,
                                  std::string_view rightKeys,
                                  std::string_view rightText) const {
    const std::string key = entryKey(wrongKeys, rightKeys, rightText);
    std::lock_guard<std::mutex> lock(mutex_);
    const auto iter = entries_.find(key);
    return iter == entries_.end() ? 0 : iter->second.count;
}

std::vector<TypoFixEntry> TypoFixStore::list() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<TypoFixEntry> out;
    out.reserve(entries_.size());
    for (const auto &[key, entry] : entries_) {
        (void)key;
        out.push_back(entry);
    }
    std::sort(out.begin(), out.end(),
              [](const TypoFixEntry &left, const TypoFixEntry &right) {
                  if (left.count != right.count) {
                      return left.count > right.count;
                  }
                  if (left.wrongKeys != right.wrongKeys) {
                      return left.wrongKeys < right.wrongKeys;
                  }
                  if (left.rightKeys != right.rightKeys) {
                      return left.rightKeys < right.rightKeys;
                  }
                  return left.rightText < right.rightText;
              });
    return out;
}

std::size_t TypoFixStore::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

std::size_t TypoFixStore::badLines() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return badLines_;
}

std::string TypoFixStore::serializeLocked() const {
    std::vector<const TypoFixEntry *> rows;
    rows.reserve(entries_.size());
    for (const auto &[key, entry] : entries_) {
        (void)key;
        rows.push_back(&entry);
    }
    std::sort(rows.begin(), rows.end(),
              [](const TypoFixEntry *left, const TypoFixEntry *right) {
                  if (left->wrongKeys != right->wrongKeys) {
                      return left->wrongKeys < right->wrongKeys;
                  }
                  if (left->rightKeys != right->rightKeys) {
                      return left->rightKeys < right->rightKeys;
                  }
                  return left->rightText < right->rightText;
              });
    std::string out;
    for (const TypoFixEntry *entry : rows) {
        out += entry->wrongKeys;
        out.push_back('\t');
        out += entry->rightKeys;
        out.push_back('\t');
        out += entry->rightText;
        out.push_back('\t');
        out += std::to_string(entry->count);
        out.push_back('\n');
    }
    return out;
}

void TypoFixStore::writeLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        cv_.wait(lock,
                 [this] { return stopping_ || dirty_; });
        if (dirty_) {
            const std::string text = serializeLocked();
            dirty_ = false;
            writing_ = true;
            lock.unlock();
            platform::writeTextFile(path_, text, true);
            lock.lock();
            writing_ = false;
            cv_.notify_all();
            continue;
        }
        if (stopping_) {
            break;
        }
    }
}

void TypoFixStore::flush() {
    if (path_.empty()) {
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    if (!writer_.joinable()) {
        if (!dirty_) {
            return;
        }
        const std::string text = serializeLocked();
        dirty_ = false;
        lock.unlock();
        platform::writeTextFile(path_, text, true);
        return;
    }
    cv_.notify_all();
    cv_.wait(lock, [this] { return !dirty_ && !writing_; });
}

} // namespace huixin
