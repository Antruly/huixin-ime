#include "correction.h"

#include "platform.h"

#include <libime/pinyin/pinyindata.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <unordered_set>
#include <utility>

namespace huixin {

namespace {

/// 整串能否切成若干合法音节。libime 的 PinyinEncoder::isValidUserPinyin
/// 对 dogn 这类串也返回 true，条件太宽；这里用 libime 的音节表做切分。
/// 音节还要能整体编码，把 u、laing 这类模糊/半截形式挡在外面。
const std::unordered_set<std::string> &syllables() {
    static const std::unordered_set<std::string> set = [] {
        std::unordered_set<std::string> result;
        for (const auto &entry : libime::getPinyinMap()) {
            const std::string pinyin(entry.pinyin());
            if (pinyin.empty() || pinyin.size() > 6) {
                continue;
            }
            bool letters = true;
            for (const char c : pinyin) {
                if (c < 'a' || c > 'z') {
                    letters = false;
                    break;
                }
            }
            if (!letters) {
                continue;
            }
            // 词表里有 kegn 这类非法条目，encodeFullPinyin 会抛异常。
            // 用老版本也有的接口，Ubuntu 22.04 的 libime 1.0.x 编得过。
            try {
                if (libime::PinyinEncoder::encodeFullPinyin(pinyin).empty()) {
                    continue;
                }
            } catch (const std::exception &) {
                continue;
            }
            result.insert(pinyin);
        }
        return result;
    }();
    return set;
}

/// 每个合法音节的前缀集合：判定「末尾半个音节」用。
/// 值只看存在与否，不保留来源，闭包首次建好后只读。
const std::unordered_set<std::string_view> &syllablePrefixes() {
    static const auto set = [] {
        std::unordered_set<std::string_view> result;
        for (const auto &syllable : syllables()) {
            std::string_view view(syllable);
            for (std::size_t len = 1; len < view.size(); ++len) {
                result.insert(view.substr(0, len));
            }
        }
        return result;
    }();
    return set;
}

/// libime 1.1.7 之前的兜底邻键表。内容与 BuiltinPinyinCorrectionProfile::Qwerty
/// 的 correctionMap() 一致：每个字母列出左右相邻键。
const std::unordered_map<char, std::string> &builtinNeighbors() {
    static const std::unordered_map<char, std::string> map = {
        {'q', "w"},  {'w', "qe"}, {'e', "wr"}, {'r', "et"}, {'t', "ry"},
        {'y', "tu"}, {'u', "yi"}, {'i', "uo"}, {'o', "ip"}, {'p', "o"},
        {'a', "s"},  {'s', "ad"}, {'d', "sf"}, {'f', "dg"}, {'g', "fh"},
        {'h', "gj"}, {'j', "hk"}, {'k', "jl"}, {'l', "k"},  {'z', "x"},
        {'x', "zc"}, {'c', "xv"}, {'v', "cb"}, {'b', "vn"}, {'n', "bm"},
        {'m', "n"},
    };
    return map;
}

/// 只认 a–z，别的字符说明不是拼音串。
bool isLetters(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        if (c < 'a' || c > 'z') {
            return false;
        }
    }
    return true;
}

/// 完整切成合法音节后取每个音节首字母；切不开返回 false。
/// 切法与 parseSyllables 一致：从头找最长音节，先到先得。
bool fullJianpin(std::string_view keys, std::string &out) {
    out.clear();
    if (!isLetters(keys) || keys.size() > 64) {
        return false;
    }
    const auto &dict = syllables();
    const std::size_t n = keys.size();
    std::vector<bool> reachable(n + 1, false);
    std::vector<std::pair<std::size_t, std::size_t>> from(n + 1);
    reachable[0] = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (!reachable[i]) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = maxLen; len >= 1; --len) {
            if (dict.contains(std::string(keys.substr(i, len))) &&
                !reachable[i + len]) {
                reachable[i + len] = true;
                from[i + len] = {i, len};
            }
        }
    }
    if (!reachable[n]) {
        return false;
    }
    std::string reversed;
    std::size_t pos = n;
    while (pos > 0) {
        const auto [prev, len] = from[pos];
        reversed.push_back(keys[prev]);
        pos = prev;
    }
    out.assign(reversed.rbegin(), reversed.rend());
    return !out.empty();
}

/// 把一行拆成两列。注释行、空行、列数不对都返回 false。
bool parseTypoLine(std::string_view line, std::string &from,
                   std::string &to) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.remove_suffix(1);
    }
    if (line.empty() || line.front() == '#') {
        return false;
    }
    const auto tab = line.find('\t');
    if (tab == std::string_view::npos) {
        return false;
    }
    from = std::string(line.substr(0, tab));
    to = std::string(line.substr(tab + 1));
    return isLetters(from) && isLetters(to);
}

void loadTypoFile(const std::string &path,
                  std::unordered_map<std::string, std::string> &typos) {
    if (path.empty()) {
        return;
    }
    std::ifstream input(path);
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        std::string from;
        std::string to;
        if (parseTypoLine(line, from, to)) {
            typos[from] = to;
        }
    }
}

/// 前置门槛，与 pinyin_core.cpp 的 promoteMinWeight 同值：
/// 来源档 0（导入）→ 0.5、1（sibling/select）→ 0.0025、≥2 → 0.04。
constexpr double kPromoteMinWeight = 0.5;
constexpr double kPromoteMinSiblingWeight = 0.0025;
constexpr double kPromoteMinStrongWeight = 0.04;

/// 按来源档取前置门槛。
double promoteMinWeight(int rank) {
    if (rank >= 2) {
        return kPromoteMinStrongWeight;
    }
    if (rank == 1) {
        return kPromoteMinSiblingWeight;
    }
    return kPromoteMinWeight;
}

/// 按 tab 拆列，行尾 \r 去掉。空列保留。
std::vector<std::string_view> splitTabFields(std::string_view line) {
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

/// 权重表最后一列是来源档；老格式没有这一列时按来源名回退。
int rowSourceRank(const std::vector<std::string_view> &fields) {
    if (fields.size() >= 9) {
        const auto &last = fields.back();
        if (!last.empty()) {
            const auto dot = last.find('.');
            if (dot == std::string_view::npos) {
                try {
                    return std::stoi(std::string(last));
                } catch (const std::exception &) {
                }
            }
        }
    }
    if (fields.size() >= 8) {
        const auto source = fields[7];
        if (source == "retype" || source == "retract") {
            return 3;
        }
        if (source == "assemble") {
            return 2;
        }
        if (source == "sibling" || source == "select" ||
            source == "fuzzy" || source == "typo") {
            return 1;
        }
    }
    return 0;
}

/// 学习权重表里够格前置的键：权重达到来源档门槛的才收。
/// 表就在用户敲错表同一目录下；读不动不算错。够格前置的键目标
/// 由学习通道给出，缩写路径不再重复补，免得扰动已学到的名次；
/// 权重不够前置的键仍让缩写路径补进来。
void loadLearnedKeys(const std::string &userTyposPath,
                     std::unordered_set<std::string> &keys) {
    if (userTyposPath.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path weights =
        std::filesystem::path(userTyposPath).parent_path() / "weights.tsv";
    if (!std::filesystem::is_regular_file(weights, ec) || ec) {
        return;
    }
    std::ifstream input(weights);
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto fields = splitTabFields(line);
        if (fields.size() < 3 || fields[0].empty()) {
            continue;
        }
        const std::string pattern(fields[0]);
        if (!isLetters(pattern)) {
            continue;
        }
        double weight = 0.0;
        try {
            weight = std::stod(std::string(fields[2]));
        } catch (const std::exception &) {
            continue;
        }
        if (!(weight > 0.0) || !std::isfinite(weight)) {
            continue;
        }
        const int rank = rowSourceRank(fields);
        if (weight >= promoteMinWeight(rank)) {
            keys.insert(pattern);
        }
    }
}

/// 学习接召回：把权重表的 pattern 与目标一起读进内存。
/// 列：pattern、目标、权重……；pattern 必须是纯字母，目标不能为空。
/// 同一 pattern 的多条按权重降序，同权按目标排，结果稳定。
void loadLearnedTargets(
    const std::string &userTyposPath,
    std::unordered_map<std::string,
                       std::vector<std::pair<double, std::string>>> &targets) {
    if (userTyposPath.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path weights =
        std::filesystem::path(userTyposPath).parent_path() / "weights.tsv";
    if (!std::filesystem::is_regular_file(weights, ec) || ec) {
        return;
    }
    std::ifstream input(weights);
    if (!input) {
        return;
    }
    std::string line;
    while (std::getline(input, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto first = line.find('\t');
        if (first == std::string::npos || first == 0) {
            continue;
        }
        const std::string pattern = line.substr(0, first);
        if (!isLetters(pattern)) {
            continue;
        }
        const auto second = line.find('\t', first + 1);
        if (second == std::string::npos || second == first + 1) {
            continue;
        }
        const std::string target = line.substr(first + 1, second - first - 1);
        if (target.empty()) {
            continue;
        }
        double weight = 0.0;
        const auto third = line.find('\t', second + 1);
        const std::string span =
            line.substr(second + 1,
                        third == std::string::npos ? std::string::npos
                                                   : third - second - 1);
        try {
            weight = std::stod(span);
        } catch (const std::exception &) {
            continue;
        }
        if (!(weight > 0.0)) {
            continue;
        }
        targets[pattern].emplace_back(weight, target);
    }
    for (auto &[pattern, entries] : targets) {
        std::sort(entries.begin(), entries.end(),
                  [](const auto &a, const auto &b) {
                      if (a.first != b.first) {
                          return a.first > b.first;
                      }
                      return a.second < b.second;
                  });
    }
}

/// 学习权重表：目标 → 学过的 pattern。少键形状判据只按文本回查用。
void loadLearnedPatternsByTarget(
    const std::unordered_map<
        std::string, std::vector<std::pair<double, std::string>>> &targets,
    std::unordered_map<std::string, std::vector<std::string>> &patterns) {
    for (const auto &[pattern, entries] : targets) {
        for (const auto &[weight, target] : entries) {
            (void)weight;
            patterns[target].push_back(pattern);
        }
    }
}

/// 一个音节与按键片段之间允许的最大编辑距离。漏元音、多打字母、
/// 敲错一位（含邻键）各算一次编辑。
constexpr int kMaxSyllableCost = 2;

/// 整串容错切分允许的编辑总数。再多就是把整条句子重新编排，不再可信。
constexpr int kMaxSegmentCost = 4;

/// 每个位置留存的路径数。只按代价取最省的几条，够覆盖多解。
constexpr std::size_t kMaxSegmentStates = 64;

/// 音节分隔符，与 pinyin_core.h 的 kKeySeparator 同一字符。
/// 这里单独写一份：pinyin_core.h 反过来包含本头文件，不能反向引用。
constexpr char kSegmentSeparator = '\'';

/// 全首字母路径：每个键各自当一个音节的缩写，音节可以只写首字母，
/// 也可以写全（`wrzs → wu'r'z'shou`）。这条路径不参与 DP 的 64 条截断。
/// 只留两条（`…'shi` / `…'shou`）：同一骨架换尾音节解出来几乎同义的句子，
/// 多一条就多一次整句解码，按键路径上不划算。
constexpr std::size_t kMaxAbbrevPaths = 2;
/// 每个位置最多试几个完整音节。再多只是噪声。
constexpr std::size_t kAbbrevBranch = 4;
/// 缩写路径最多几个音节。简拼补档只收 2–4 个汉字的词形，同界：
/// 五个键全当缩写（`wrzsx`）多出来的只是尾巴噪声，不改已有解码。
constexpr std::size_t kMaxAbbrevSyllables = 4;
/// 递归节点上限。缩写最多出 3 条，64 个节点足够走到它们。
constexpr std::size_t kMaxAbbrevNodes = 64;
/// 缩写路径只给 4–6 键的串生成。更长的串每个键都当缩写只剩噪声
/// （`zzzqqq` 一类），更短的串 DP 本来就试得到。与简拼补档的键窗口同界。
constexpr std::size_t kMinAbbrevKeys = 4;
constexpr std::size_t kMaxAbbrevKeys = 6;

/// 高频音节顺序，只用于缩写路径每个位置取前几个。
/// 没列到的字母按字典序；表里没有的音节跳过。
const char *abbrevPreference(char first) {
    switch (first) {
    case 's':
        return "shi shou shuo si suo shan shen shao shang sheng shu shui sha";
    case 'w':
        return "wu wo wei wa wan wang wen wai";
    case 'r':
        return "ren ri re ran rang rao ru rong rou";
    case 'z':
        return "zhi zai zhe zi zuo zui zen zou zu";
    case 'y':
        return "yi you yao yu yong yue yuan yin yang ying";
    case 'j':
        return "jiu jian jin jie jia ji ju jing jue";
    case 'd':
        return "de dao dui da dong di duo dai dang deng";
    case 'g':
        return "ge guo gai gan gang gao gei gen geng gong";
    case 'l':
        return "le li lai lao liang lin ling lu luo lun";
    case 't':
        return "ta tian tong ti tou tuan tang te teng";
    case 'c':
        return "chi cai cong ci cuo ceng can cao ce";
    case 'b':
        return "bu bei bai ban bao ben bing bian bie";
    case 'n':
        return "ni nian nin nong na nai nan nei neng";
    case 'm':
        return "mei men ma mai man mang mao mi ming mo mou";
    case 'h':
        return "hui hao he hai han hang heng hong hou hua";
    case 'x':
        return "xi xiao xin xing xia xian xiang xu xue";
    case 'q':
        return "qi qian qing qiu qu quan que qin qiang";
    case 'f':
        return "fa fan fang fei fen feng fu fo fou";
    case 'k':
        return "ke kai kan kang kao ken keng kong kou ku";
    case 'p':
        return "pi pian pin ping po pu pai pan pang pao";
    case 'a':
        return "a ai an ang ao";
    case 'e':
        return "e en er ei ou";
    case 'o':
        return "ou o";
    default:
        return nullptr;
    }
}

/// 音节表按 string_view 再存一份：缩写递归里逐段比对不分配。
/// 底层字符串由 syllables() 的静态表持有，引用稳定。
const std::unordered_set<std::string_view> &syllableViews() {
    static const auto set = [] {
        std::unordered_set<std::string_view> result;
        result.reserve(syllables().size());
        for (const auto &syllable : syllables()) {
            result.insert(syllable);
        }
        return result;
    }();
    return set;
}

/// 音节按首字母分组，按字典序排好。缩写路径与 DP 共用这一份。
const std::unordered_map<char, std::vector<std::string>> &syllablesByFirst() {
    static const auto groups = [] {
        std::unordered_map<char, std::vector<std::string>> result;
        for (const auto &syllable : syllables()) {
            result[syllable.front()].push_back(syllable);
        }
        for (auto &entry : result) {
            std::sort(entry.second.begin(), entry.second.end());
        }
        return result;
    }();
    return groups;
}

/// 每个键当首字母时可选的完整音节：按高频顺序取前几个，不足按字典序补齐。
/// 只依赖音节表，首次用时建一次；缩写递归每层直接查，不再新建容器。
const std::vector<std::string> &abbrevChoices(char first) {
    static const auto table = [] {
        std::unordered_map<char, std::vector<std::string>> result;
        const auto &groups = syllablesByFirst();
        for (const auto &[key, group] : groups) {
            std::vector<std::string> &choices = result[key];
            std::unordered_set<std::string> seen;
            if (const char *pref = abbrevPreference(key)) {
                std::string_view rest(pref);
                while (!rest.empty() && choices.size() < kAbbrevBranch) {
                    const auto end = rest.find(' ');
                    const std::size_t len =
                        end == std::string_view::npos ? rest.size() : end;
                    const std::string syllable(rest.substr(0, len));
                    rest.remove_prefix(std::min(rest.size(), len + 1));
                    if (syllable.empty() || !seen.insert(syllable).second) {
                        continue;
                    }
                    if (std::binary_search(group.begin(), group.end(),
                                           syllable)) {
                        choices.push_back(syllable);
                    }
                }
            }
            for (const auto &syllable : group) {
                if (choices.size() >= kAbbrevBranch) {
                    break;
                }
                if (!seen.insert(syllable).second) {
                    continue;
                }
                choices.push_back(syllable);
            }
        }
        return result;
    }();
    static const std::vector<std::string> empty;
    const auto iter = table.find(first);
    return iter == table.end() ? empty : iter->second;
}

/// 全首字母路径单独生成，不经过 DP 的状态截断。
/// 键序逐位推进：连续几个键正好拼成一个音节时整段对上（`wurzs` 的 `wu`）；
/// 否则单个键当一个音节的首字母，首尾优先写全音节（`wu`、`shou`），
/// 中间优先只写首字母（`r`、`z`）。首尾先写全是缩写最常见的形状。
/// 路径缓冲与音节串全程复用，单个节点的分配只在 path 增长时发生。
void appendAbbrevPaths(std::string_view input,
                       std::vector<std::string> &paths) {
    std::string path;
    path.reserve(input.size() + kMaxAbbrevSyllables * 6);
    std::size_t nodes = 0;
    std::size_t parts = 0;
    const std::size_t n = input.size();
    const auto visit = [&](const auto &self, std::size_t pos) -> void {
        if (paths.size() >= kMaxAbbrevPaths || nodes >= kMaxAbbrevNodes ||
            parts > kMaxAbbrevSyllables) {
            return;
        }
        ++nodes;
        if (pos == n) {
            if (!path.empty() &&
                std::find(paths.begin(), paths.end(), path) == paths.end()) {
                paths.push_back(path);
            }
            return;
        }
        const std::size_t saved = path.size();
        const auto recurse = [&](std::string_view part, std::size_t len) {
            if (!path.empty()) {
                path.push_back(kSegmentSeparator);
            }
            path.append(part);
            ++parts;
            self(self, pos + len);
            --parts;
            path.resize(saved);
        };
        // 1. 整段对上：连续键正好拼成一个音节，长的先试。
        const std::size_t maxLen = std::min<std::size_t>(6, n - pos);
        std::size_t exact = 0;
        for (std::size_t len = maxLen; len >= 2 && exact < kAbbrevBranch;
             --len) {
            const std::string_view syllable = input.substr(pos, len);
            if (!syllableViews().contains(syllable)) {
                continue;
            }
            recurse(syllable, len);
            ++exact;
            if (paths.size() >= kMaxAbbrevPaths || nodes >= kMaxAbbrevNodes) {
                return;
            }
        }
        // 2. 单键当一个音节：完整音节与裸首字母两种写法。
        if (syllablesByFirst().find(input[pos]) == syllablesByFirst().end()) {
            return;
        }
        const bool edge = pos == 0 || pos + 1 == n;
        const char bare[1] = {input[pos]};
        const std::string_view bareView(bare, 1);
        if (!edge) {
            recurse(bareView, 1);
            if (paths.size() >= kMaxAbbrevPaths || nodes >= kMaxAbbrevNodes) {
                return;
            }
        }
        const auto &choices = abbrevChoices(input[pos]);
        std::size_t taken = 0;
        for (const auto &syllable : choices) {
            if (taken >= kAbbrevBranch) {
                break;
            }
            ++taken;
            recurse(syllable, 1);
            if (paths.size() >= kMaxAbbrevPaths || nodes >= kMaxAbbrevNodes) {
                return;
            }
        }
        if (edge) {
            recurse(bareView, 1);
        }
    };
    visit(visit, 0);
}

/// 两个字符串的编辑距离，超过 kMaxSyllableCost 时返回 -1。
/// 长度差先挡一道，省掉大部分无用计算。
/// 替换只认邻键：真正的敲错几乎都在相邻键上，远处换字母是在改词，
/// 不能算手滑。非邻键替换按 3 计，超过上限即被拒。
int alignCost(std::string_view syllable, std::string_view text,
              const std::unordered_map<char, std::string> &neighbors) {
    const auto near = [&neighbors](char a, char b) {
        const auto iter = neighbors.find(a);
        if (iter == neighbors.end()) {
            return false;
        }
        return iter->second.find(b) != std::string::npos;
    };
    const std::size_t n = syllable.size();
    const std::size_t m = text.size();
    if (n > m + kMaxSyllableCost || m > n + kMaxSyllableCost) {
        return -1;
    }
    // 音节最多 6 键、片段最多 8 键，栈上数组够用。
    constexpr std::size_t kMaxAlignLen = 16;
    if (m >= kMaxAlignLen) {
        return -1;
    }
    std::array<int, kMaxAlignLen> prevprev{};
    std::array<int, kMaxAlignLen> prev{};
    std::array<int, kMaxAlignLen> cur{};
    for (std::size_t j = 0; j <= m; ++j) {
        prev[j] = static_cast<int>(j);
    }
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= m; ++j) {
            const char a = syllable[i - 1];
            const char b = text[j - 1];
            const int substitute =
                prev[j - 1] +
                (a == b ? 0 : (near(a, b) || near(b, a) ? 1 : 3));
            const int drop = prev[j] + 1;
            const int add = cur[j - 1] + 1;
            int best = std::min({substitute, drop, add});
            // 相邻换位算一次手滑：jaing 对齐 jiang 只花 1，不比漏键贵。
            if (i > 1 && j > 1 && syllable[i - 1] == text[j - 2] &&
                syllable[i - 2] == text[j - 1]) {
                best = std::min(best, prevprev[j - 2] + 1);
            }
            cur[j] = best;
        }
        prevprev = prev;
        prev = cur;
    }
    const int cost = prev[m];
    return cost <= kMaxSyllableCost ? cost : -1;
}

/// 末尾/开头片段补全：1–2 键的片段是若干完整音节的开头时，按音节先验
/// 补成整音节。只补一半，另一半必须能切成合法音节，否则仍是整串重排，
/// 不在这里收。写错的串里最常见的形状就是漏了半个音节
/// （`tiez` → `tie'zhi`、`jping` → `jian'ping`）。
constexpr std::size_t kMaxCompletionFragments = 2;
/// 一个片段最多补几个音节，按先验顺序取。
constexpr std::size_t kMaxCompletionChoices = 4;

/// 片段能补成的完整音节，按音节先验排序，短的、常用的在前。
/// 片段本身就是一个音节时不算补全。
std::vector<std::string> completionChoices(std::string_view fragment,
                                           std::size_t limit) {
    std::vector<std::string> out;
    if (fragment.empty() || fragment.size() > kMaxCompletionFragments) {
        return out;
    }
    const auto &groups = syllablesByFirst();
    const auto iter = groups.find(fragment.front());
    if (iter == groups.end()) {
        return out;
    }
    std::unordered_set<std::string> seen;
    const auto take = [&](std::string_view syllable) {
        if (out.size() >= limit || syllable.size() <= fragment.size() ||
            syllable.compare(0, fragment.size(), fragment) != 0) {
            return;
        }
        if (seen.insert(std::string(syllable)).second) {
            out.emplace_back(syllable);
        }
    };
    // 先按高频音节表；表里没有的再按字典序补齐。
    if (const char *pref = abbrevPreference(fragment.front())) {
        std::string_view rest(pref);
        while (!rest.empty() && out.size() < limit) {
            const auto end = rest.find(' ');
            const std::size_t len =
                end == std::string_view::npos ? rest.size() : end;
            take(rest.substr(0, len));
            rest.remove_prefix(std::min(rest.size(), len + 1));
        }
    }
    for (const auto &syllable : iter->second) {
        if (out.size() >= limit) {
            break;
        }
        take(syllable);
    }
    return out;
}

/// 某一位换成邻键后整串就能切开：这是换键手滑（`dadap` 的 p→o），
/// 不是漏了半个音节。这类串交给逐位对齐，补全不参与。
bool isSingleKeySlip(std::string_view keys,
                     const std::unordered_map<char, std::string> &neighbors) {
    std::string candidate(keys);
    for (std::size_t pos = 0; pos < candidate.size(); ++pos) {
        const auto iter = neighbors.find(candidate[pos]);
        if (iter == neighbors.end()) {
            continue;
        }
        for (const char replacement : iter->second) {
            const char saved = candidate[pos];
            candidate[pos] = replacement;
            const bool valid = Corrector::isValidPinyin(candidate);
            candidate[pos] = saved;
            if (valid) {
                return true;
            }
        }
    }
    return false;
}

/// 「缺键」的唯一口径：片段是某个音节的严格前缀，且自身不是完整音节。
/// 已是完整音节（`ge`）或多出键、不是任何音节开头（`mk`），都不算缺键，
/// 补全不参与，交回原串自己的 DP/缩写读法。
bool isMissingSyllableTail(std::string_view fragment) {
    if (fragment.empty() || Corrector::isValidPinyin(fragment)) {
        return false;
    }
    const auto &groups = syllablesByFirst();
    const auto iter = groups.find(fragment.front());
    if (iter == groups.end()) {
        return false;
    }
    for (const auto &syllable : iter->second) {
        if (syllable.size() > fragment.size() &&
            syllable.compare(0, fragment.size(), fragment) == 0) {
            return true;
        }
    }
    return false;
}

/// 补全路径：整串切成「合法部分 + 半个音节」时，把半个音节按先验补全。
/// 两侧各试 1–2 键：`tie'zhi`（尾）、`jian'ping`（头）、`bei'jing`（头）。
/// 结果保持先验顺序，调用方放在切分结果的最前面。
/// 首部与尾部分开处理：尾部缺键补出来的是同一个头接上完整尾音节
/// （`duoguim'ke`），与改动前一样前置；首部缺键补出来的是整串重排
/// （`jping` 的 `jiu'ping`），只记一笔 `headMissing`，由调用方跳过。
void appendCompletionPaths(std::string_view input,
                           std::vector<std::string> &paths,
                           bool &headMissing, std::size_t limit) {
    const std::size_t n = input.size();
    if (limit == 0 || n < 4) {
        return;
    }
    std::string path;
    path.reserve(n + 6);
    const auto push = [&path](std::vector<std::string> &paths,
                              std::string_view head,
                              std::string_view syllable) {
        path.assign(head);
        if (!path.empty() && !syllable.empty()) {
            path.push_back(kSegmentSeparator);
        }
        path.append(syllable);
        if (std::find(paths.begin(), paths.end(), path) == paths.end()) {
            paths.push_back(path);
        }
    };
    // 片段长的先试：`be` 已经是一个音节的完整开头，比单个 `b` 更确定。
    // 每个片段各给一份名额，短片段不能把长片段挤掉。
    for (std::size_t tail = kMaxCompletionFragments; tail >= 1; --tail) {
        if (tail >= n || n - tail < 2) {
            continue;
        }
        const std::string_view head = input.substr(0, n - tail);
        if (!Corrector::isValidPinyin(head)) {
            continue;
        }
        const std::string_view fragment = input.substr(n - tail);
        if (!isMissingSyllableTail(fragment)) {
            continue;
        }
        for (const auto &syllable :
             completionChoices(fragment, kMaxCompletionChoices)) {
            if (paths.size() >= limit) {
                return;
            }
            push(paths, head, syllable);
        }
    }
    for (std::size_t head = kMaxCompletionFragments; head >= 1; --head) {
        if (head >= n || n - head < 2) {
            continue;
        }
        const std::string_view rest = input.substr(head);
        if (!Corrector::isValidPinyin(rest)) {
            continue;
        }
        if (isMissingSyllableTail(input.substr(0, head))) {
            headMissing = true;
            return;
        }
    }
}

/// 双读拆分的唯一形状：整串自己是一个音节，同时能拆成「声母段 + 零声母韵母」。
/// 后段必须有实际韵母（元音打头、至少两键、不是 ng）：`tuan` → `tu|an`、
/// `xian` → `xi|an`。`ng`、`o`、`e` 这类也在音节表里，不加这道门每个
/// -iang/-iao 串都会多出 `jia|ng`、`xia|o` 这样的硬拆。前段至少两键，
/// 单键的 `a|…` 不算这种形状。
/// 拆读不花编辑，代价 0；仍走 kMaxSegmentCost 这一道上限。
void appendSplitReadings(std::string_view input,
                         std::vector<CorrectionVariant> &out,
                         std::size_t limit) {
    if (!syllables().contains(std::string(input))) {
        return;
    }
    constexpr std::string_view kVowels = "aeiouv";
    std::string path;
    for (std::size_t cut = 2; cut + 2 <= input.size() && out.size() < limit;
         ++cut) {
        const std::string_view head = input.substr(0, cut);
        const std::string_view tail = input.substr(cut);
        if (tail == "ng" || kVowels.find(tail.front()) == std::string_view::npos ||
            !syllables().contains(std::string(head)) ||
            !syllables().contains(std::string(tail))) {
            continue;
        }
        path.assign(head);
        path.push_back(kSegmentSeparator);
        path.append(tail);
        const bool duplicate =
            std::any_of(out.begin(), out.end(),
                        [&path](const CorrectionVariant &variant) {
                            return variant.keys == path;
                        });
        if (!duplicate) {
            out.push_back({path, CorrectionRule::Segment});
        }
    }
}

/// 学习召回只收这条权重以上的目标：低于它的多是几次零星选择攒出来的，
/// 拿来补候选会把真正的解码结果挤下去。
constexpr double kMinLearnedNearWeight = 0.5;

/// 学习召回只认三个字母以上的 pattern。单字母、双字母的 pattern 多是
/// 导入时带进来的缩写，任何串都在它们的一位邻域里，只会制造噪声。
constexpr std::size_t kMinLearnedNearPattern = 5;

/// 按键是不是 pattern 的子序列：少打一个字母后按键正好嵌在读音里。
/// 与 pinyin_core 的少键形状门同一判据，corrector 不能反向依赖它。
bool keysFitPattern(std::string_view pattern, std::string_view keys) {
    if (keys.empty() || keys.size() >= pattern.size()) {
        return false;
    }
    std::size_t i = 0;
    for (const char c : pattern) {
        if (i < keys.size() && c == keys[i]) {
            ++i;
        }
    }
    return i == keys.size();
}

/// 最像手滑的相邻位：双字母韵母（两个元音挨着）或 zh / ch / sh 声母内。
bool isLikelyTransposePair(char a, char b) {
    const auto vowel = [](char c) {
        return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ||
               c == 'v';
    };
    if (vowel(a) && vowel(b)) {
        return true;
    }
    if ((a == 'z' || a == 'c' || a == 's') && b == 'h') {
        return true;
    }
    if (a == 'h' && (b == 'z' || b == 'c' || b == 's')) {
        return true;
    }
    // 鼻韵母里元音与 n / g 挨着：en/ne、in/ni、an/na、eng/neg 这类；
    // ng 两位也对调（dogn 的 g、n）。
    if ((vowel(a) && (b == 'n' || b == 'g' || b == 'h')) ||
        ((a == 'n' || a == 'g' || a == 'h') && vowel(b))) {
        return true;
    }
    if ((a == 'n' && b == 'g') || (a == 'g' && b == 'n')) {
        return true;
    }
    return false;
}

/// 换位后的候选里，被对调的那两位是否落在同一个音节里。
/// jaing→jiang 是（同属 jiang）；jaing→ajing 不是（a|jing 跨音节）。
/// 只在候选本身是合法拼音时调用。
bool swapInsideOneSyllable(std::string_view keys, std::size_t pos) {
    const auto &views = syllableViews();
    const std::size_t n = keys.size();
    std::vector<char> prefix(n + 1, 0);
    std::vector<char> suffix(n + 1, 0);
    prefix[0] = 1;
    for (std::size_t i = 0; i < n; ++i) {
        if (!prefix[i]) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (views.contains(keys.substr(i, len))) {
                prefix[i + len] = 1;
            }
        }
    }
    if (!prefix[n]) {
        return false;
    }
    suffix[n] = 1;
    for (std::size_t i = n; i-- > 0;) {
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (views.contains(keys.substr(i, len)) && suffix[i + len]) {
                suffix[i] = 1;
                break;
            }
        }
    }
    for (std::size_t start = 0; start <= pos; ++start) {
        if (!prefix[start]) {
            continue;
        }
        const std::size_t low = pos + 2 - start;
        const std::size_t high = std::min<std::size_t>(6, n - start);
        for (std::size_t len = low; len <= high; ++len) {
            if (suffix[start + len] &&
                views.contains(keys.substr(start, len))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::string typoJianpin(std::string_view keys) {
    if (!isLetters(keys) || keys.size() < 2) {
        return {};
    }
    std::string out;
    if (fullJianpin(keys, out)) {
        return out;
    }
    // 末尾一截半音节：前面能完整切开，剩下 1–5 个字母是某个音节的前缀。
    // jius = jiu + s、jiush = jiu + sh，都取末尾声母首字母。
    const auto &prefixes = syllablePrefixes();
    for (std::size_t cut = keys.size() - 1; cut >= 1; --cut) {
        const std::string_view rem = keys.substr(cut);
        if (rem.empty() || rem.size() > 5 || !prefixes.contains(rem)) {
            continue;
        }
        std::string head;
        if (fullJianpin(keys.substr(0, cut), head)) {
            out = std::move(head);
            out.push_back(rem.front());
            return out;
        }
    }
    // 一次相邻换位后整串能切开：jaing → jiang → j。
    for (const auto &candidate :
         Corrector::transpositions(keys, kTransposeMaxAttempts)) {
        if (fullJianpin(candidate, out)) {
            return out;
        }
    }
    return {};
}

std::string pinyinJianpin(std::string_view pinyin) {
    if (pinyin.empty()) {
        return {};
    }
    std::string out;
    std::size_t start = 0;
    while (start <= pinyin.size()) {
        const auto quote = pinyin.find('\'', start);
        const auto end = quote == std::string_view::npos ? pinyin.size()
                                                         : quote;
        const std::string_view syllable = pinyin.substr(start, end - start);
        if (syllable.empty() || !isLetters(syllable)) {
            return {};
        }
        out.push_back(syllable.front());
        if (quote == std::string_view::npos) {
            break;
        }
        start = quote + 1;
    }
    return out;
}

std::vector<TypoCommonEntry>
loadTypoCommonFile(const std::string &path) {
    std::vector<TypoCommonEntry> entries;
    if (path.empty()) {
        return entries;
    }
    std::ifstream input(path);
    if (!input) {
        return entries;
    }
    std::string line;
    while (std::getline(input, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto tab = line.find('\t');
        if (tab == std::string::npos || tab == 0) {
            continue;
        }
        const std::string wrong = line.substr(0, tab);
        const std::string right = line.substr(tab + 1);
        if (!isLetters(wrong) || right.empty() ||
            right.find('\t') != std::string::npos) {
            continue;
        }
        entries.push_back(TypoCommonEntry{wrong, right});
    }
    return entries;
}

std::vector<std::string> Corrector::transpositions(std::string_view keys,
                                                   std::size_t limit) {
    std::vector<std::string> out;
    if (!isLetters(keys) || keys.size() < 2 || limit == 0) {
        return out;
    }
    if (limit > kTransposeMaxAttempts) {
        limit = kTransposeMaxAttempts;
    }
    const std::size_t n = keys.size();
    std::string candidate(keys);
    std::size_t tried = 0;
    std::vector<std::string> sameSyllable;
    std::vector<std::string> crossSyllable;
    std::vector<std::string> unparsed;
    const auto pushUnique = [](std::vector<std::string> &list,
                               const std::string &value) {
        if (std::find(list.begin(), list.end(), value) == list.end()) {
            list.push_back(value);
        }
    };
    for (int pass = 0; pass < 2 && tried < limit; ++pass) {
        for (std::size_t i = 0; i + 1 < n && tried < limit; ++i) {
            const char a = keys[i];
            const char b = keys[i + 1];
            if (a == b) {
                continue;
            }
            if ((pass == 0) != isLikelyTransposePair(a, b)) {
                continue;
            }
            ++tried;
            candidate[i] = b;
            candidate[i + 1] = a;
            if (isValidPinyin(candidate)) {
                // 同音节内的换位更像手滑，排前面；跨音节的合法串
                // （jaing 换出的 ajing）排后面一起保留——丢掉会改变
                // 既有候选集合（hauzhi 的画质会掉到第 1 名）。
                if (swapInsideOneSyllable(candidate, i)) {
                    pushUnique(sameSyllable, candidate);
                } else {
                    pushUnique(crossSyllable, candidate);
                }
            } else {
                // 留给末尾半音节补全（tongc）等调用方自己再筛。
                pushUnique(unparsed, candidate);
            }
            candidate[i] = a;
            candidate[i + 1] = b;
        }
    }
    out.reserve(sameSyllable.size() + crossSyllable.size() +
                unparsed.size());
    for (auto &value : sameSyllable) {
        out.push_back(std::move(value));
    }
    for (auto &value : crossSyllable) {
        out.push_back(std::move(value));
    }
    for (auto &value : unparsed) {
        out.push_back(std::move(value));
    }
    return out;
}

void Corrector::setCommonTypos(std::vector<TypoCommonEntry> entries) {
    commonTypos_.clear();
    for (auto &entry : entries) {
        if (!isLetters(entry.wrongKeys) || entry.rightText.empty()) {
            continue;
        }
        auto &rights = commonTypos_[entry.wrongKeys];
        if (std::find(rights.begin(), rights.end(), entry.rightText) ==
            rights.end()) {
            rights.push_back(std::move(entry.rightText));
        }
    }
}

std::vector<std::string>
Corrector::commonTypoRightTexts(std::string_view keys) const {
    std::vector<std::string> out;
    const auto iter = commonTypos_.find(std::string(keys));
    if (iter == commonTypos_.end()) {
        return out;
    }
    return iter->second;
}

std::vector<std::string>
Corrector::learnedTargetsNear(std::string_view keys, std::size_t limit) const {
    std::vector<std::string> out;
    if (limit == 0 || !isLetters(keys) ||
        keys.size() < kMinLearnedNearPattern ||
        keys.size() > 16) {
        return out;
    }
    const std::string input(keys);
    struct Hit {
        double weight = 0.0;
        const std::string *target = nullptr;
        int edit = 0;
    };
    std::vector<Hit> hits;
    int editKind = 0;
    // 每个相邻串只查一次：不同编辑可能落到同一个串。
    std::unordered_set<std::string> probed;
    const auto probe = [&](std::string candidate) {
        if (candidate.size() < kMinLearnedNearPattern ||
            candidate.size() > 16 || !isLetters(candidate) ||
            !probed.insert(candidate).second) {
            return;
        }
        const auto iter = learnedTargets_.find(candidate);
        if (iter == learnedTargets_.end()) {
            return;
        }
        for (const auto &[weight, target] : iter->second) {
            if (weight < kMinLearnedNearWeight || target.empty()) {
                continue;
            }
            hits.push_back(Hit{weight, &target, editKind});
        }
    };
    const std::size_t n = input.size();
    // 多打一位：逐位删掉。删末位后仍是合法全拼时不召回：原串解码本身
    // 已经覆盖这个前缀读法，召回只是把同一个常用解重复一遍，还会挡住
    // 真正的纠正目标（yixiea 的 一些 之于 一下）。删完变非法串的仍召回，
    // 那一位是词的一部分，召回是唯一证据（nijixi 的 你继续 之于 nijix）。
    editKind = 1;
    for (std::size_t i = 0; i < n; ++i) {
        std::string candidate = input;
        candidate.erase(i, 1);
        if (i + 1 == n && Corrector::isValidPinyin(candidate)) {
            continue;
        }
        probe(std::move(candidate));
    }
    // 敲错一位：逐位换字母。
    editKind = 2;
    for (std::size_t i = 0; i < n; ++i) {
        std::string candidate = input;
        for (char c = 'a'; c <= 'z'; ++c) {
            if (c == input[i]) {
                continue;
            }
            candidate[i] = c;
            probe(candidate);
        }
    }
    // 漏打一位：逐位插字母。
    editKind = 3;
    for (std::size_t i = 0; i <= n; ++i) {
        for (char c = 'a'; c <= 'z'; ++c) {
            std::string candidate = input;
            candidate.insert(candidate.begin() + static_cast<long>(i), c);
            probe(std::move(candidate));
        }
    }
    // 相邻两位换位。
    editKind = 4;
    for (std::size_t i = 0; i + 1 < n; ++i) {
        if (input[i] == input[i + 1]) {
            continue;
        }
        std::string candidate = input;
        std::swap(candidate[i], candidate[i + 1]);
        probe(std::move(candidate));
    }
    const auto editRank = [](int edit) {
        switch (edit) {
        case 3:
            return 0; // 少打一位最常见，先信插入
        case 1:
            return 1; // 多打一位
        case 4:
            return 2; // 相邻换位
        default:
            return 3; // 换错字母最不可信
        }
    };
    std::stable_sort(hits.begin(), hits.end(),
                     [&editRank](const Hit &a, const Hit &b) {
                         if (a.weight != b.weight) {
                             return a.weight > b.weight;
                         }
                         if (editRank(a.edit) != editRank(b.edit)) {
                             return editRank(a.edit) < editRank(b.edit);
                         }
                         return *a.target < *b.target;
                     });
    for (const auto &hit : hits) {
        if (out.size() >= limit) {
            break;
        }
        if (std::find(out.begin(), out.end(), *hit.target) != out.end()) {
            continue;
        }
        out.push_back(*hit.target);
    }
    return out;
}

bool Corrector::hasLearnedTargets(std::string_view keys) const {
    const auto iter = learnedTargets_.find(std::string(keys));
    return iter != learnedTargets_.end() && !iter->second.empty();
}

std::vector<std::string>
Corrector::learnedTargetsFor(std::string_view keys) const {
    std::vector<std::string> out;
    if (keys.empty() || !isLetters(keys)) {
        return out;
    }
    const auto iter = learnedTargets_.find(std::string(keys));
    if (iter == learnedTargets_.end()) {
        return out;
    }
    for (const auto &entry : iter->second) {
        const std::string &target = entry.second;
        if (target.empty()) {
            continue;
        }
        if (std::find(out.begin(), out.end(), target) != out.end()) {
            continue;
        }
        out.push_back(target);
    }
    return out;
}

bool Corrector::learnedKeysShortFor(std::string_view text,
                                    std::string_view keys) const {
    if (text.empty() || keys.empty() || !isLetters(keys)) {
        return false;
    }
    const auto iter = learnedPatternsByTarget_.find(std::string(text));
    if (iter == learnedPatternsByTarget_.end()) {
        return false;
    }
    for (const auto &pattern : iter->second) {
        if (keysFitPattern(pattern, keys)) {
            return true;
        }
    }
    return false;
}

const char *ruleName(CorrectionRule rule) {
    switch (rule) {
    case CorrectionRule::Typo:
        return "typo";
    case CorrectionRule::Swap:
        return "swap";
    case CorrectionRule::Delete:
        return "delete";
    case CorrectionRule::Insert:
        return "insert";
    case CorrectionRule::Neighbor:
        return "neighbor";
    case CorrectionRule::Segment:
        return "segment";
    case CorrectionRule::None:
        break;
    }
    return "none";
}

Corrector::Corrector() = default;
Corrector::~Corrector() = default;

void Corrector::load(const std::string &systemPath,
                     const std::string &userPath) {
    typos_.clear();
    learnedKeys_.clear();
    learnedTargets_.clear();
    learnedPatternsByTarget_.clear();
    loadTypoFile(systemPath, typos_);
    // 用户表在后，同键覆盖系统表。
    loadTypoFile(userPath, typos_);
    loadLearnedKeys(userPath, learnedKeys_);
    loadLearnedTargets(userPath, learnedTargets_);
    loadLearnedPatternsByTarget(learnedTargets_, learnedPatternsByTarget_);
}

void Corrector::setNeighborMap(
    const std::unordered_map<char, std::string> &map) {
    if (map.empty()) {
        neighbors_ = builtinNeighbors();
        return;
    }
    neighbors_ = map;
}

bool Corrector::isValidPinyin(std::string_view keys) {
    if (!isLetters(keys)) {
        return false;
    }
    // 同一个串在一次按键里会被查很多遍（原串 + 每个变体），缓存一下。
    static thread_local std::unordered_map<std::string, bool> cache;
    if (cache.size() > 4096) {
        cache.clear();
    }
    if (const auto iter = cache.find(std::string(keys)); iter != cache.end()) {
        return iter->second;
    }
    const bool result = splitValid(keys);
    cache.emplace(std::string(keys), result);
    return result;
}

bool Corrector::splitValid(std::string_view keys) {
    const auto &dict = syllableViews();
    const std::size_t n = keys.size();
    // 常见按键串都在 128 以内，栈上标记省掉每次查找的堆分配。
    if (n < 128) {
        std::array<bool, 128> reachable{};
        reachable[0] = true;
        for (std::size_t i = 0; i < n; ++i) {
            if (!reachable[i]) {
                continue;
            }
            const std::size_t maxLen = std::min<std::size_t>(6, n - i);
            for (std::size_t len = 1; len <= maxLen; ++len) {
                if (dict.contains(keys.substr(i, len))) {
                    reachable[i + len] = true;
                }
            }
        }
        return reachable[n];
    }
    std::vector<bool> reachable(n + 1, false);
    reachable[0] = true;
    for (std::size_t i = 0; i < n; ++i) {
        if (!reachable[i]) {
            continue;
        }
        const std::size_t maxLen = std::min<std::size_t>(6, n - i);
        for (std::size_t len = 1; len <= maxLen; ++len) {
            if (dict.contains(keys.substr(i, len))) {
                reachable[i + len] = true;
            }
        }
    }
    return reachable[n];
}

bool Corrector::isPinyinSyllable(std::string_view syllable) {
    if (syllable.empty() || syllable.size() > 6) {
        return false;
    }
    return syllableViews().contains(syllable);
}

bool Corrector::completesTruncatedSyllable(std::string_view keys) {
    if (keys.size() < 2) {
        return false;
    }
    const auto &prefixes = syllablePrefixes();
    // 末尾至少留 1 个字母，前面至少剩 2 个字母，否则按首字母串处理。
    for (std::size_t tail = 1; tail <= 5 && tail < keys.size(); ++tail) {
        if (keys.size() - tail < 2) {
            break;
        }
        const std::string_view rest = keys.substr(0, keys.size() - tail);
        if (!splitValid(rest)) {
            continue;
        }
        if (prefixes.contains(keys.substr(keys.size() - tail))) {
            return true;
        }
    }
    return false;
}

bool Corrector::shouldRepair(std::string_view keys) const {
    if (!isLetters(keys) || keys.size() < 2) {
        return false;
    }
    // 显式敲错表多短都信。
    if (typos_.contains(std::string(keys))) {
        return true;
    }
    // 规则只在三个字母以上启用，`do` `zh` 这类打一半的串不猜。
    if (keys.size() < 3) {
        return false;
    }
    return !isValidPinyin(keys);
}

std::vector<CorrectionVariant> Corrector::variants(std::string_view keys) const {
    std::vector<CorrectionVariant> out;
    if (!isLetters(keys)) {
        return out;
    }
    const std::string input(keys);

    // 1. 敲错表整串命中，优先级最高。
    if (const auto iter = typos_.find(input); iter != typos_.end()) {
        out.push_back({iter->second, CorrectionRule::Typo});
        return out;
    }

    // 合法拼音不动，这是不回归的底线。
    if (isValidPinyin(input)) {
        return out;
    }

    // 单键还没成串，不猜。
    if (input.size() < 2) {
        return out;
    }

    static constexpr std::size_t kMaxVariants = 3;
    const auto &neighbors = neighbors_.empty() ? builtinNeighbors() : neighbors_;

    // 去重、限长、只收能切分成音节的串。
    auto push = [&out, &input](std::string candidate,
                               CorrectionRule rule) -> bool {
        if (candidate == input || out.size() >= kMaxVariants ||
            !isValidPinyin(candidate)) {
            return false;
        }
        for (const auto &existing : out) {
            if (existing.keys == candidate) {
                return false;
            }
        }
        out.push_back({std::move(candidate), rule});
        return true;
    };

    // 2. 相邻两位换位（transposition）：jaing → jiang、zhnog → zhong。
    for (auto &candidate :
         Corrector::transpositions(input, kTransposeMaxAttempts)) {
        if (out.size() >= kMaxVariants) {
            return out;
        }
        push(std::move(candidate), CorrectionRule::Swap);
    }

    // 3. 删掉一位。
    for (std::size_t i = 0; i < input.size() && out.size() < kMaxVariants; ++i) {
        std::string candidate = input;
        candidate.erase(i, 1);
        push(std::move(candidate), CorrectionRule::Delete);
    }

    // 4. 插入一位。
    for (std::size_t pos = 0;
         pos <= input.size() && out.size() < kMaxVariants; ++pos) {
        for (char c = 'a'; c <= 'z' && out.size() < kMaxVariants; ++c) {
            std::string candidate = input;
            candidate.insert(candidate.begin() + static_cast<long>(pos), c);
            push(std::move(candidate), CorrectionRule::Insert);
        }
    }

    // 5. 邻键替换。
    for (std::size_t pos = 0; pos < input.size() && out.size() < kMaxVariants;
         ++pos) {
        const auto iter = neighbors.find(input[pos]);
        if (iter == neighbors.end()) {
            continue;
        }
        for (const char replacement : iter->second) {
            std::string candidate = input;
            candidate[pos] = replacement;
            push(std::move(candidate), CorrectionRule::Neighbor);
        }
    }

    return out;
}

std::vector<CorrectionVariant> Corrector::segments(std::string_view keys,
                                                   std::size_t limit) const {
    std::vector<CorrectionVariant> out;
    if (!isLetters(keys) || keys.size() < 3 || limit == 0) {
        return out;
    }
    // 能严格切开的串走原路径，这里只留切不开的。
    // 整串本身是合法单音节时再看双读：`tuan` 既是 `tuan`，也是 `tu|an`。
    if (splitValid(keys)) {
        appendSplitReadings(keys, out, limit);
        return out;
    }
    const std::string input(keys);
    const auto &neighbors =
        neighbors_.empty() ? builtinNeighbors() : neighbors_;
    const auto &byFirst = syllablesByFirst();
    struct State {
        int cost = 0;
        std::size_t parts = 0;
        std::string path;
    };
    // 代价小的优先；同代价时音节少的优先，再按串排，保证结果稳定。
    const auto better = [](const State &a, const State &b) {
        if (a.cost != b.cost) {
            return a.cost < b.cost;
        }
        if (a.parts != b.parts) {
            return a.parts < b.parts;
        }
        return a.path < b.path;
    };
    std::vector<std::vector<State>> front(input.size() + 1);
    front[0].push_back(State{});
    for (std::size_t i = 0; i < input.size(); ++i) {
        auto &states = front[i];
        if (states.empty()) {
            continue;
        }
        std::sort(states.begin(), states.end(), better);
        states.erase(std::unique(states.begin(), states.end(),
                                 [](const State &a, const State &b) {
                                     return a.path == b.path;
                                 }),
                     states.end());
        if (states.size() > kMaxSegmentStates) {
            states.resize(kMaxSegmentStates);
        }
        const std::size_t remain = input.size() - i;
        const std::string_view rest = std::string_view(input).substr(i);
        // 音节可能整段对上，也可能首字母被多打一位挤开：两种都试。
        const char first[2] = {
            input[i],
            i + 1 < input.size() ? input[i + 1] : input[i],
        };
        for (std::size_t k = 0; k < 2; ++k) {
            if (k == 1 && first[1] == first[0]) {
                continue;
            }
            const auto group = byFirst.find(first[k]);
            if (group == byFirst.end()) {
                continue;
            }
            for (const auto &syllable : group->second) {
                // 片段长度在音节长度上下 kMaxSyllableCost 以内。
                const std::size_t low =
                    syllable.size() > kMaxSyllableCost
                        ? syllable.size() - kMaxSyllableCost
                        : 1;
                const std::size_t high = std::min(
                    remain, syllable.size() + kMaxSyllableCost);
                for (std::size_t len = low; len <= high; ++len) {
                    const int cost = alignCost(syllable, rest.substr(0, len),
                                           neighbors);
                    if (cost < 0) {
                        continue;
                    }
                    for (const auto &state : states) {
                        if (state.cost + cost > kMaxSegmentCost) {
                            continue;
                        }
                        State next;
                        next.cost = state.cost + cost;
                        next.parts = state.parts + 1;
                        next.path = state.path;
                        if (!next.path.empty()) {
                            next.path.push_back(kSegmentSeparator);
                        }
                        next.path.append(syllable);
                        front[i + len].push_back(std::move(next));
                    }
                }
            }
        }
    }

    auto &last = front[input.size()];
    std::sort(last.begin(), last.end(), better);
    last.erase(std::unique(last.begin(), last.end(),
                           [](const State &a, const State &b) {
                               return a.path == b.path;
                           }),
               last.end());
    // 缩写路径只保留「每个键各自当一个音节首字母」的那种形状：至少 4 段，
    // 且中间有单字母段（`wu'r'z'shou`）。中间全是完整音节的（`ben'jian`）
    // DP 自己就切得出，再追加只是多解一次整句，按键路径上白花时间。
    std::vector<std::string> abbrevPaths;
    if (!last.empty() && input.size() >= kMinAbbrevKeys &&
        input.size() <= kMaxAbbrevKeys &&
        !learnedKeys_.contains(input)) {
        appendAbbrevPaths(input, abbrevPaths);
        abbrevPaths.erase(
            std::remove_if(abbrevPaths.begin(), abbrevPaths.end(),
                           [](const std::string &path) {
                               std::size_t parts = 0;
                               bool middleBare = false;
                               std::string_view rest = path;
                               while (!rest.empty()) {
                                   const auto cut =
                                       rest.find(kSegmentSeparator);
                                   const std::string_view part =
                                       rest.substr(0, cut);
                                   if (parts > 0 && part.size() == 1) {
                                       middleBare = true;
                                   }
                                   ++parts;
                                   if (cut == std::string_view::npos) {
                                       break;
                                   }
                                   rest.remove_prefix(cut + 1);
                               }
                               return parts < 4 || !middleBare;
                           }),
            abbrevPaths.end());
    }
    // 补全路径排在最前：整串只差一个半音节时，按先验补全比逐位对齐
    // 更贴原意（`tiez` 的 `tie'zhi` 之于 `tie'za`）。
    // 尾部补全沿用改动前的写法：前置整串解一次。
    std::vector<std::string> completionPaths;
    bool headMissing = false;
    if (!isSingleKeySlip(input, neighbors)) {
        appendCompletionPaths(input, completionPaths, headMissing, limit);
    }
    if (!completionPaths.empty()) {
        for (const auto &path : completionPaths) {
            out.push_back({path, CorrectionRule::Segment});
        }
        return out;
    }
    // 首部缺键的补全读法是整串重排（`jping` 的 `jiu'ping`），原串往往
    // 已经解得出目标；补进来只会占解析类前置名额，把目标从前 3 挤后。
    // 这类串不追加 DP 与缩写，交回原串自己的解码。
    if (headMissing) {
        return out;
    }
    // 缩写路径占名额：DP 只取剩余名额，前缀顺序不动。
    // 头文件承诺「最多 limit 条」，缩写自己也按 limit 截。
    if (abbrevPaths.size() > limit) {
        abbrevPaths.resize(limit);
    }
    const std::size_t dpLimit = limit - abbrevPaths.size();
    // DP 结果一条不动、顺序不变，按剩余名额截断。
    for (const auto &state : last) {
        if (out.size() >= dpLimit) {
            break;
        }
        out.push_back({state.path, CorrectionRule::Segment});
    }
    // 缩写路径接在 DP 结果之后，只去重。
    for (const auto &path : abbrevPaths) {
        bool duplicate = false;
        for (const auto &existing : out) {
            if (existing.keys == path) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            out.push_back({path, CorrectionRule::Segment});
        }
    }
    return out;
}

std::string defaultSystemTyposPath() {
    {
        const std::filesystem::path local = "data/typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec)) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data/typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec)) {
            return source.string();
        }
    }
#endif
#ifdef HUIXIN_TYPO_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_TYPO_DIR) / "typos.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec)) {
            return installed.string();
        }
    }
#endif
    return {};
}

std::string defaultUserTyposPath() {
    const std::string base = platform::dataDir();
    if (base.empty()) {
        return {};
    }
    return base + "/learning/typos.tsv";
}

std::string defaultSystemTypoCommonPath() {
    {
        const std::filesystem::path local = "data/typo-common.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(local, ec)) {
            return local.string();
        }
    }
#ifdef HUIXIN_SOURCE_DIR
    {
        const std::filesystem::path source =
            std::filesystem::path(HUIXIN_SOURCE_DIR) / "data/typo-common.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(source, ec)) {
            return source.string();
        }
    }
#endif
#ifdef HUIXIN_TYPO_DIR
    {
        const std::filesystem::path installed =
            std::filesystem::path(HUIXIN_TYPO_DIR) / "typo-common.tsv";
        std::error_code ec;
        if (std::filesystem::is_regular_file(installed, ec)) {
            return installed.string();
        }
    }
#endif
    return {};
}

} // namespace huixin
