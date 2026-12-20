#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace huixin {

/// 候选窗翻页状态：页大小、当前页、页内光标与选择下标。
/// 与具体 UI 工具包无关，fcitx5 之外的新宿主可直接复用同一套口径：
/// size() / textAt(i) / cursorIndex() 都是页内口径；next() / prev() 翻页
/// 并把光标复位成 -1；setGlobalCursorIndex(n) 不翻页，不在当前页则 -1。
class PagedCandidates {
public:
    void setPageSize(int pageSize);
    int pageSize() const { return pageSize_; }

    void append(std::string text);
    void clear();

    int totalSize() const { return static_cast<int>(items_.size()); }
    /// 当前页条数。
    int size() const;
    /// 当前页第 index 条的文本；越界返回空串。
    const std::string &textAt(int index) const;

    int currentPage() const { return page_; }
    bool hasPrev() const { return page_ > 0; }
    bool hasNext() const;
    void next();
    void prev();

    /// 页内光标，页首没有光标时为 -1。
    int cursorIndex() const { return cursor_; }
    void setGlobalCursorIndex(int globalIndex);
    /// 选中当前页第 index 条，返回它的文本；越界返回空串。
    std::string select(int index) const;

private:
    std::vector<std::string> items_;
    int pageSize_ = 5;
    int page_ = 0;
    int cursor_ = -1;
};

} // namespace huixin
