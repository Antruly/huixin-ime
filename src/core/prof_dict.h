#pragma once

#include "user_dict.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace huixin {

/// 三张随包发的专业词表。顺序就是合并顺序 code → med → law。
enum class ProfPack { code, med, law };

/// 三个开关的掩码。默认全关；全关时 match() 一条都不出。
struct ProfMask {
    bool code = false;
    bool med = false;
    bool law = false;

    bool any() const { return code || med || law; }
    bool contains(ProfPack pack) const;

    bool operator==(const ProfMask &other) const {
        return code == other.code && med == other.med && law == other.law;
    }
};

/// 三张表的路径。空串表示这一包没装。
struct ProfDictPaths {
    std::string code;
    std::string med;
    std::string law;
};

/// 安装目录优先，开发树兜底；找不到返回空串。
std::string defaultProfDictPath(ProfPack pack);

/// 三张表按同一套三段兜底定位。
ProfDictPaths defaultProfDictPaths();

/// 专业词库：读三张 `词<TAB>拼音` 表，与用户词库共用解析口径。
/// 构造时读盘一次，按键路径只查内存。
/// 拼音段数必须等于词的字数，词取 2–4 字；不满足的行记为坏行。
class ProfDict {
public:
    struct Entry {
        std::string word;
        /// 去掉空格的比较串。
        std::string pinyin;
        /// 原始拼音的分段数，探针据此核对字数。
        std::size_t syllables = 0;
    };

    /// paths 为空或文件不存在 => 该包为空，enabled() 为 false，不报错。
    explicit ProfDict(ProfDictPaths paths = defaultProfDictPaths());

    /// 该包有没有读到有效条目。
    bool enabled(ProfPack pack) const;

    /// 该包的有效条目数；重复词只算第一条。
    std::size_t size(ProfPack pack) const;

    /// 三张表的坏行总数。
    std::size_t badLines() const { return badLines_; }

    /// 该包的有效条目，按文件顺序；探针逐条核对用。
    const std::vector<Entry> &entries(ProfPack pack) const;

    /// 按键串去掉 `'` 后与条目拼音（去空格）整串相等则命中。
    /// 按 code → med → law 合并，同一文本只留第一条，最多 kMaxMatches 条。
    /// mask 全关时直接返回空，不碰条目。
    std::vector<std::string> match(std::string_view keys,
                                   const ProfMask &mask) const;

    /// 一次按键最多展示几条专业词。
    static constexpr std::size_t kMaxMatches = UserDict::kMaxMatches;

    /// 单包条目上限。超过就拒绝加载整包，不静默截断。
    static constexpr std::size_t kMaxProfessionEntries = 5000;

private:
    struct Pack {
        std::vector<Entry> entries;
        /// 去空格拼音 → 词（按文件顺序）。按键路径只查这张表。
        std::unordered_map<std::string, std::vector<std::string>> byPinyin;
    };

    void load(ProfPack pack, const std::string &path);

    // 按下标访问，不用 std::array：避免在 core 头里额外拉容器头。
    Pack packs_[3];
    std::size_t badLines_ = 0;
};

} // namespace huixin
