#pragma once

#include <string>

namespace huixin {

/// 一条候选。correction 标记这条候选走了敲错纠正，M3 排序要用；
/// rule 是修正规则，没修正时为空串；source 是 origin 或修正串本身；
/// badge 是候选标记，空串、`●`、`○`、`短语`、`词`、`模糊`、`表情`、`符号`，
/// 由 rerank()、短语/用户词表插入与表情表产出。上屏时只拼在序号后（`1●`、`1短`），
/// 不并进候选文本。
/// phrase 标记这条来自用户短语表或用户词库，不参与拼音打分与学习。
/// emoji 标记这条来自表情/符号表，同样不参与拼音打分与学习。
/// fuzzy 标记这条来自模糊音展开；延迟模式触发后排在精确候选后的指定位置。
/// plainText 非空时是上屏与学习用的纯文本，text 只用于展示（带拼音标注）。
struct Candidate {
    std::string text;
    bool correction = false;
    bool sentence = false;
    std::string rule;
    std::string source;
    std::string badge;
    bool phrase = false;
    bool fuzzy = false;
    bool emoji = false;
    std::string plainText{};
    /// 常错表（B326）学到的纠正候选：学到的正确串与带标注展示文本。
    bool typoFix = false;
    std::string typoWrongKeys{};
    std::string typoRightKeys{};
};

} // namespace huixin
