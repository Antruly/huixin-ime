#pragma once

#include <cstddef>
#include <string>

namespace huixin::importer {

/// 与学习器同一套目录规则：$XDG_DATA_HOME/huixin，缺省 ~/.local/share/huixin。
/// 拿不到用户目录返回空串。
std::string defaultDataHome();

struct ImportOptions {
    /// 源 learning 目录，只读。
    std::string from;
    /// 数据根目录；产物写 <to>/learning/。
    std::string to;
    /// 覆盖已有 weights.tsv；默认跳过。
    bool replace = false;
    /// 只解析计数，不建目录、不写文件。
    bool dryRun = false;
};

struct ImportResult {
    /// 有效的选择行数。
    std::size_t choices = 0;
    /// 去重后的权重行数，一份 pattern→target 一行。
    std::size_t words = 0;
    /// 有效的 ngram 行数。
    std::size_t ngram = 0;
    std::size_t badLines = 0;
    std::size_t ngramBadLines = 0;
    bool wroteWeights = false;
    bool wroteNgram = false;
};

/// 读源目录，按需写 <to>/learning/weights.tsv 与 ngram.tsv。
/// dryRun 只统计。失败时 error 带原因，返回 false。
bool runImport(const ImportOptions &options, ImportResult &result,
               std::string &error);

} // namespace huixin::importer
