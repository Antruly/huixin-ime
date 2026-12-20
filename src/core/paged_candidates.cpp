#include "paged_candidates.h"

#include <algorithm>
#include <utility>

namespace huixin {

namespace {

const std::string kEmpty;

} // namespace

void PagedCandidates::setPageSize(int pageSize) {
    pageSize_ = std::max(1, pageSize);
    page_ = 0;
    cursor_ = -1;
}

void PagedCandidates::append(std::string text) {
    items_.push_back(std::move(text));
}

void PagedCandidates::clear() {
    items_.clear();
    page_ = 0;
    cursor_ = -1;
}

int PagedCandidates::size() const {
    const int start = page_ * pageSize_;
    const int total = totalSize();
    if (start >= total) {
        return 0;
    }
    return std::min(pageSize_, total - start);
}

const std::string &PagedCandidates::textAt(int index) const {
    if (index < 0 || index >= size()) {
        return kEmpty;
    }
    return items_[static_cast<std::size_t>(page_ * pageSize_ + index)];
}

bool PagedCandidates::hasNext() const {
    return (page_ + 1) * pageSize_ < totalSize();
}

void PagedCandidates::next() {
    if (!hasNext()) {
        return;
    }
    ++page_;
    cursor_ = -1;
}

void PagedCandidates::prev() {
    if (!hasPrev()) {
        return;
    }
    --page_;
    cursor_ = -1;
}

void PagedCandidates::setGlobalCursorIndex(int globalIndex) {
    const int start = page_ * pageSize_;
    const int local = globalIndex - start;
    cursor_ = (local >= 0 && local < size()) ? local : -1;
}

std::string PagedCandidates::select(int index) const {
    return textAt(index);
}

} // namespace huixin
