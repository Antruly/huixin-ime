#pragma once

#include "core/config.h"

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace huixin_cli {

/// 设置页的显示与写盘顺序。config_probe 与 huixin-settings 共用。
const std::vector<std::string> &configKeys();

/// 去掉 -/_ 并转小写，`PageSize` 与 `page-size` 归一到同一个名字。
std::string normalizeKey(std::string_view key);

/// 归一后的键名还原成配置文件里的写法；未知键返回空串。
std::string canonicalKey(std::string_view key);

/// 宽松布尔：true/false/1/0/yes/no，大小写不敏感。配置探针用。
bool parseBool(std::string_view text, bool &out);

/// 严格布尔：只认 true/false/1/0，大小写不敏感。命令行 set 用。
bool parseBoolStrict(std::string_view text, bool &out);

/// 完整整数，不接受尾随字符或空白。
bool parseInt(std::string_view text, int &out);

/// 该键是不是布尔项。
bool isBoolKey(std::string_view canonical);

/// 取当前值，布尔统一成小写 true/false。未知键返回 false。
/// 模板兼容 core 的 CoreConfig 与宿主带说明的 HuixinConfig。
template <typename Config>
bool readKeyValue(const Config &config, std::string_view key,
                  std::string &out) {
    const std::string name = canonicalKey(key);
    if (name.empty()) {
        return false;
    }
    if (name == "PageSize") {
        out = std::to_string(config.PageSize.value());
        return true;
    }
    if (name == "RetopSeconds") {
        out = std::to_string(config.RetopSeconds.value());
        return true;
    }
    if (name == "ContextWeight") {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.2f",
                      config.ContextWeight.value());
        out = buffer;
        return true;
    }
    if (name == "GreedyDecayMode") {
        out = huixin::greedyDecayModeText(config.GreedyDecayMode.value());
        return true;
    }
    if (name == "GreedyDecayTime") {
        out = std::to_string(config.GreedyDecayTime.value());
        return true;
    }
    if (name == "GreedyDecayChars") {
        out = std::to_string(config.GreedyDecayChars.value());
        return true;
    }
    if (name == "SmartSetSeconds") {
        out = std::to_string(config.SmartSetSeconds.value());
        return true;
    }
    if (name == "Shuangpin") {
        switch (config.Shuangpin.value()) {
        case huixin::ShuangpinScheme::flypy:
            out = "flypy";
            return true;
        case huixin::ShuangpinScheme::ms:
            out = "ms";
            return true;
        case huixin::ShuangpinScheme::abc:
            out = "abc";
            return true;
        case huixin::ShuangpinScheme::none:
            out = "none";
            return true;
        }
        return false;
    }
    bool value = false;
    if (name == "DualTrack") {
        value = config.DualTrack.value();
    } else if (name == "Learning") {
        value = config.Learning.value();
    } else if (name == "Migration") {
        value = config.Migration.value();
    } else if (name == "EventLog") {
        value = config.EventLog.value();
    } else if (name == "ClearLearning") {
        value = config.ClearLearning.value();
    } else if (name == "ShowFullPinyin") {
        value = config.ShowFullPinyin.value();
    } else if (name == "Traditional") {
        value = config.Traditional.value();
    } else if (name == "Punctuation") {
        value = config.Punctuation.value();
    } else if (name == "SmartPunctuation") {
        value = config.SmartPunctuation.value();
    } else if (name == "Assoc") {
        value = config.Assoc.value();
    } else if (name == "FuzzyZhiChiShi") {
        value = config.FuzzyZhiChiShi.value();
    } else if (name == "FuzzyNL") {
        value = config.FuzzyNL.value();
    } else if (name == "FuzzyNasal") {
        value = config.FuzzyNasal.value();
    } else if (name == "FuzzyDelay") {
        value = config.FuzzyDelay.value();
    } else if (name == "TypoFix") {
        value = config.TypoFix.value();
    } else if (name == "SmartSet") {
        value = config.SmartSet.value();
    } else if (name == "ProfCode") {
        value = config.ProfCode.value();
    } else if (name == "ProfMed") {
        value = config.ProfMed.value();
    } else if (name == "ProfLaw") {
        value = config.ProfLaw.value();
    } else if (name == "Money") {
        value = config.Money.value();
    } else {
        return false;
    }
    out = value ? "true" : "false";
    return true;
}

} // namespace huixin_cli
