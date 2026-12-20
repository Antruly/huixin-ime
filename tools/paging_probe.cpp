// huixin-paging-probe：候选翻页语义的离线断言。
// 只构造 core 的 PagedCandidates（每页 5 条、15 条假候选），
// 不接输入法、不读文件。逐条打印 PASS / FAIL，末行汇总。
// 退出码：0 全过，1 有失败。
//
// 断言的语义：
//   size() / textAt(i) / cursorIndex() 都是页内口径；
//   next() / prev() 翻页并把光标复位成 -1；
//   setGlobalCursorIndex(n) 不翻页。

#include "core/paged_candidates.h"

#include <cstdio>
#include <string>

namespace {

int gTotal = 0;
int gFailures = 0;

void check(const char *name, bool ok, const std::string &detail) {
    ++gTotal;
    if (!ok) {
        ++gFailures;
    }
    std::printf("%s\t%s\t%s\n", ok ? "PASS" : "FAIL", name,
                detail.c_str());
}

std::string textAt(const huixin::PagedCandidates &list, int index) {
    return list.textAt(index);
}

std::string cellLabel(int index) {
    return "c" + std::to_string(index);
}

std::string flag(bool value) { return value ? "1" : "0"; }

huixin::PagedCandidates makeList() {
    huixin::PagedCandidates list;
    list.setPageSize(5);
    for (int i = 0; i < 15; ++i) {
        list.append(cellLabel(i));
    }
    // 不设光标：页首的 cursorIndex 应为 -1。
    return list;
}

} // namespace

int main() {
    auto list = makeList();

    // 第 1 页：size 是当前页条数，页内下标从 0 起。
    check("fresh", list.cursorIndex() == -1 && list.size() == 5 &&
                       textAt(list, 0) == "c0",
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " size=" + std::to_string(list.size()) +
              " candidate(0)=" + textAt(list, 0));

    // 翻到第 2 页：textAt(0) 变成全局第 6 条，光标复位 -1。
    list.next();
    check("after next()", list.cursorIndex() == -1 &&
                              list.size() == 5 &&
                              textAt(list, 0) == "c5",
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " size=" + std::to_string(list.size()) +
              " candidate(0)=" + textAt(list, 0));
    check("after next().hasPrev", list.hasPrev(),
          "hasPrev=" + flag(list.hasPrev()));

    // 再翻一页到第 3 页，后面没有页了。
    list.next();
    check("after next() x2", list.cursorIndex() == -1 &&
                                 textAt(list, 0) == "c10" &&
                                 !list.hasNext(),
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " candidate(0)=" + textAt(list, 0) +
              " hasNext=" + flag(list.hasNext()));

    // 翻回来，页内下标继续只描述当前页。
    list.prev();
    check("after prev()", list.cursorIndex() == -1 &&
                              textAt(list, 0) == "c5",
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " candidate(0)=" + textAt(list, 0));

    // 数字键走页内下标：第 2 页 index=0 选到 c5，不是 c0。
    const std::string selected = list.select(0);
    check("select page index 0", selected == "c5",
          "selected=" + selected);

    // setGlobalCursorIndex 只在当前页换算，不翻页。
    list.setGlobalCursorIndex(7);
    check("setGlobalCursorIndex(7)",
          list.cursorIndex() == 2 && textAt(list, 0) == "c5",
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " candidate(0)=" + textAt(list, 0));

    // 不在当前页的下标不改页，光标变 -1。
    list.setGlobalCursorIndex(12);
    check("setGlobalCursorIndex(12)",
          list.cursorIndex() == -1 && textAt(list, 0) == "c5",
          "cursorIndex=" + std::to_string(list.cursorIndex()) +
              " candidate(0)=" + textAt(list, 0));

    std::printf("total=%d pass=%d fail=%d\n", gTotal,
                gTotal - gFailures, gFailures);
    return gFailures == 0 ? 0 : 1;
}
