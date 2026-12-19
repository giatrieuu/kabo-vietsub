#include "battle_packet_internal.h"
#include "packet_parser.h"
#include "app_host.h"
#include "ui_bridge.h"

namespace BattlePacket {
namespace {
// ============================================================================
// Buff 名称常量 (参考 AS3 BufData.as BUF_NAME)
// ============================================================================
struct BufNameEntry {
    int id;
    const wchar_t* name;
};

static const BufNameEntry BUF_NAME_ENTRIES[] = {
    {1, L"Choáng"}, {2, L"Chảy máu"}, {3, L"Tốc độ giảm"}, {4, L"Tốc độ tăng"},
    {5, L"Phòng thủ giảm"}, {6, L"Phòng thủ tăng"}, {7, L"Tấn công giảm"}, {8, L"Tấn công tăng"},
    {9, L"Trúng độc"}, {10, L"Nhận sát thương phép bất thường"}, {11, L"Nhận sát thương vật lý bất thường"},
    {12, L"Không thể dùng kỹ năng vật lý"}, {14, L"Không thể dùng kỹ năng pháp thuật"},
    {18, L"Pháp thuật giảm"}, {19, L"Pháp thuật tăng"}, {20, L"Chính xác tăng"}, {21, L"Chính xác giảm"},
    {22, L"Kháng tính tăng"}, {23, L"Kháng tính giảm"}, {26, L"Ngủ"}, {27, L"Mê hoặc"},
    {28, L"Mệt mỏi"}, {29, L"Thiêu đốt"}, {30, L"Cuồng nộ"}, {31, L"Tê liệt"},
    {32, L"Hỗn loạn"}, {33, L"Hút máu"}, {34, L"Ngạt thở"}, {36, L"Hồi máu"},
    {37, L"Hồi máu"}, {47, L"Đóng băng"}, {48, L"Sát thương gấp đôi khi HP bản thân dưới 50%"},
    {49, L"Xóa toàn bộ trạng thái có lợi"}, {50, L"Xóa toàn bộ trạng thái bất lợi"},
    {62, L"Hồi máu"}, {63, L"Xóa toàn bộ trạng thái bất lợi"}
};

// 特殊 Buff ID 数组 (需要根据 param1 正负判断增益/减益)
static const int SPECIAL_BUF_IDS[] = {3, 4, 5, 6, 7, 8, 18, 19, 21, 20, 23, 22};
static const wchar_t* FindBuiltInBufName(int bufId) {
    for (const auto& entry : BUF_NAME_ENTRIES) {
        if (entry.id == bufId) {
            return entry.name;
        }
    }
    return nullptr;
}

static bool IsSpecialBufId(int bufId) {
    for (int id : SPECIAL_BUF_IDS) {
        if (id == bufId) {
            return true;
        }
    }
    return false;
}
static const BattleEntity* FindBattleEntityByUniqueId(const BattleData& battle, int32_t uniqueId) {
    if (uniqueId == 0) return nullptr;
    for (const auto& pet : battle.myPets) {
        if (!pet.placeholder && pet.uniqueId == uniqueId) return &pet;
    }
    for (const auto& pet : battle.otherPets) {
        if (!pet.placeholder && pet.uniqueId == uniqueId) return &pet;
    }
    return nullptr;
}
static const BattleEntity* FindBattleEntityBySid(const BattleData& battle, int32_t sid) {
    if (sid == 0) return nullptr;  // 0 = 未填，别匹配到 sid 也为 0 的占位妖怪
    for (const auto& pet : battle.myPets) {
        if (pet.sid == sid && pet.state == 1) return &pet;
    }
    for (const auto& pet : battle.otherPets) {
        if (pet.sid == sid && pet.state == 1) return &pet;
    }
    for (const auto& pet : battle.myPets) {
        if (pet.sid == sid) return &pet;
    }
    for (const auto& pet : battle.otherPets) {
        if (pet.sid == sid) return &pet;
    }
    return nullptr;
}
void AppendJsonString(std::wstring& out, const std::wstring& value) {
    out += L"\"" + UIBridge::EscapeJsonString(value) + L"\"";
}

void AppendBattleSkillJson(std::wstring& out, const BattleSkill& skill) {
    out += L"{\"id\":" + std::to_wstring(skill.id);
    out += L",\"name\":";
    AppendJsonString(out, skill.name);
    out += L",\"pp\":" + std::to_wstring(skill.pp);
    out += L",\"maxPp\":" + std::to_wstring(skill.maxPp) + L"}";
}

void AppendBattleBufJson(std::wstring& out, const BufData& buf) {
    out += L"{\"bufId\":" + std::to_wstring(buf.bufId);
    out += L",\"name\":";
    AppendJsonString(out, buf.name);
    out += L",\"tipString\":";
    AppendJsonString(out, buf.tipString);
    out += L",\"round\":" + std::to_wstring(buf.round);
    out += L",\"param1\":" + std::to_wstring(buf.param1);
    out += L",\"param2\":" + std::to_wstring(buf.param2);
    out += L",\"param3\":" + std::to_wstring(buf.param3);
    out += L",\"param4\":" + std::to_wstring(buf.param4);
    out += L",\"leftOrRight\":" + std::to_wstring(buf.leftOrRight);
    out += L",\"addOrRemove\":" + std::to_wstring(buf.addOrRemove) + L"}";
}

void AppendBattleEntityJson(std::wstring& out, const BattleEntity& pet) {
    out += L"{\"spiritId\":" + std::to_wstring(pet.spiritId);
    out += L",\"name\":";
    AppendJsonString(out, pet.name);
    out += L",\"sid\":" + std::to_wstring(pet.sid);
    out += L",\"uniqueId\":" + std::to_wstring(pet.uniqueId);
    out += L",\"userId\":" + std::to_wstring(pet.userId);
    out += L",\"groupType\":" + std::to_wstring(pet.groupType);
    out += L",\"state\":" + std::to_wstring(pet.state);
    out += L",\"rawState\":" + std::to_wstring(pet.rawState);
    out += L",\"mNum\":" + std::to_wstring(pet.mNum);
    out += L",\"hasMNum\":" + std::wstring(pet.hasMNum ? L"true" : L"false");
    out += L",\"placeholder\":" + std::wstring(pet.placeholder ? L"true" : L"false");
    out += L",\"hp\":" + std::to_wstring(pet.hp);
    out += L",\"maxHp\":" + std::to_wstring(pet.maxHp);
    out += L",\"level\":" + std::to_wstring(pet.level);
    out += L",\"elem\":" + std::to_wstring(pet.elem);
    out += L",\"skills\":[";
    for (size_t i = 0; i < pet.skills.size(); ++i) {
        if (i) out += L",";
        AppendBattleSkillJson(out, pet.skills[i]);
    }
    out += L"],\"bufArr\":[";
    for (size_t i = 0; i < pet.bufArr.size(); ++i) {
        if (i) out += L",";
        AppendBattleBufJson(out, pet.bufArr[i]);
    }
    out += L"]}";
}

void AppendBattleTeamJson(std::wstring& out, const std::vector<BattleEntity>& team) {
    out += L"[";
    for (size_t i = 0; i < team.size(); ++i) {
        if (i) out += L",";
        AppendBattleEntityJson(out, team[i]);
    }
    out += L"]";
}
}  // namespace

/**
 * @brief 解析属性强化/弱化等级
 * @details 游戏里攻击/防御/速度/法术/抗性/命中的增减状态都是 1~6 级，
 *          AS3 的 BufData.tipString 也是直接拿 param1 当等级用（param1 + "级"）。
 *          所以正常封包里 param1 就在 1~6；一旦出现 1000000 这类定点/百分比编码
 *          或字段错位，旧代码会拼出"速度提升1000000级"这种天文数字。
 *          优先归一 param2，再试 param1 与低位等级兜底；
 *          无法归一时返回 0，名称不追加等级，避免展示异常数字。
 */
static int ResolveBufLevel(int param1, int param2) {
    auto normalize = [](long long raw) -> int {
        if (raw < 0) raw = -raw;
        if (raw >= 1 && raw <= 6) return static_cast<int>(raw);
        static const long long kScales[] = {1000000LL, 100000LL, 10000LL, 1000LL, 100LL, 10LL};
        for (long long scale : kScales) {
            if (raw % scale != 0) continue;
            const long long scaled = raw / scale;
            if (scaled >= 1 && scaled <= 6) return static_cast<int>(scaled);
        }
        return 0;
    };
    // 实测封包：param1 = 10000006（10*1e6 + 6 这类定点值），param2 = 2，
    // 游戏内显示的是 2 级 —— 等级取的是 param2；param1 只是该状态的数值。
    int level = normalize(param2);
    if (level == 0) level = normalize(param1);
    if (level == 0 && param1 >= 1000000) {
        // param1 形如 <定点值>*10 + 等级，低位数字就是等级（兜底）。
        const int low = param1 % 10;
        if (low >= 1 && low <= 6) level = low;
    }
    return level;
}

/**
 * @brief 获取 Buff 名称
 * @param bufId Buff ID
 * @param param1 参数1 (用于特殊 Buff 的等级判断)
 * @return Buff 名称
 */
std::wstring GetBufName(int bufId, int param1, int param2) {
    // 先从 bufInfo.xml 加载的数据中查找
    std::wstring loadedName;
    if (LookupBufName(bufId, loadedName)) return loadedName;

    // 使用内置的名称映射
    const wchar_t* builtInName = FindBuiltInBufName(bufId);
    if (builtInName != nullptr) {
        std::wstring baseName = builtInName;

        if (IsSpecialBufId(bufId)) {
            const int level = ResolveBufLevel(param1, param2);
            if (level >= 1) {
                return baseName + L" " + std::to_wstring(level) + L" cấp";
            }
        }
        return baseName;
    }

    return L"Trạng thái không rõ";
}

/**
 * @brief 获取 Buff 提示文本
 * @param bufId Buff ID
 * @param param1 参数1
 * @param param2 参数2
 * @return 提示文本
 */
std::wstring GetBufTipString(int bufId, int param1, int param2) {
    // 先从 bufInfo.xml 加载的数据中查找
    std::wstring desc = LookupBufDescription(bufId);

    if (!desc.empty()) {
        // 替换占位符
        size_t pos;
        if ((pos = desc.find(L"#num1#")) != std::wstring::npos) {
            desc.replace(pos, 6, std::to_wstring(param1));
        }
        if ((pos = desc.find(L"#num2#")) != std::wstring::npos) {
            desc.replace(pos, 6, std::to_wstring(param2));
        }
        return desc;
    }

    // 返回基本名称（带上解析出的等级，保证与名称一致）
    return GetBufName(bufId, param1, param2);
}

std::wstring EntityLabel(const BattleEntity& pet) {
    if (pet.placeholder) return std::wstring(L"Yêu quái chưa lộ diện");
    return pet.name.empty() ? (std::wstring(L"Yêu quái ") + std::to_wstring(pet.spiritId)) : pet.name;
}

std::wstring EntityLabelBySid(const BattleData& battle, int32_t sid) {
    if (const BattleEntity* pet = FindBattleEntityBySid(battle, sid)) return EntityLabel(*pet);
    return sid == 0 ? std::wstring(L"Yêu quái không rõ") : (std::wstring(L"Yêu quái ") + std::to_wstring(sid));
}

void SendJson(const wchar_t* type, const std::wstring& json) {
    PacketParser::SendToUI(type, json);
}

void SendPrompt(const wchar_t* type, const std::wstring& prompt) {
    if (!prompt.empty()) PacketParser::SendToUI(type, prompt);
}

/**
 * @brief 把"出战索引"归一成合法值。
 * @details BattleData::myActiveIndex/otherActiveIndex 用 -1 表示"还没确定"。
 *          必须区分"未设置"和"=0"：两者都当作 0 的话，BATTLE_START 里
 *          `state == 1` 的兜底永远失效，UI 就会一直画第 0 只。
 */
int32_t ResolveBattleActiveIndex(const std::vector<BattleEntity>& team, int32_t index) {
    if (index >= 0 && index < static_cast<int32_t>(team.size())) return index;
    for (size_t i = 0; i < team.size(); ++i) {
        if (!team[i].placeholder && team[i].state == 1) return static_cast<int32_t>(i);
    }
    for (size_t i = 0; i < team.size(); ++i) {
        if (!team[i].placeholder) return static_cast<int32_t>(i);
    }
    return -1;  // 空队伍：明确给出"没有出战妖怪"，别退化成 0
}

void PublishSnapshot() {
    // 没有主窗口就没有 WebView2，后面所有 ExecuteJS 都是空转——直接返回。
    if (!AppHost::GetMainWindow()) {
        return;
    }

    uint64_t sessionId = 0;
    const BattleData battle = BattleSession::Instance().Snapshot(&sessionId);

    // 非战斗态只发一条清空指令，不序列化任何实体。
    if (!battle.active) {
        UIBridge::Instance().ExecuteJS(
            L"if(window.clearBattleUI) { window.clearBattleUI(" +
            std::to_wstring(sessionId) + L"); }");
        return;
    }

    std::wstring jsData = L"{";
    jsData += L"\"active\":true";
    jsData += L",\"sessionId\":" + std::to_wstring(sessionId);
    jsData += L",\"myPets\":";
    AppendBattleTeamJson(jsData, battle.myPets);
    jsData += L",\"otherPets\":";
    AppendBattleTeamJson(jsData, battle.otherPets);
    jsData += L",\"myActiveIndex\":" + std::to_wstring(ResolveBattleActiveIndex(battle.myPets, battle.myActiveIndex));
    jsData += L",\"otherActiveIndex\":" + std::to_wstring(ResolveBattleActiveIndex(battle.otherPets, battle.otherActiveIndex));
    jsData += L",\"battleType\":" + std::to_wstring(battle.battleType);
    jsData += L",\"escape\":" + std::to_wstring(battle.escape);
    jsData += L",\"round\":" + std::to_wstring(battle.round);
    jsData += L"}";

    UIBridge::Instance().ExecuteJS(L"if(window.updateBattleUI) { window.updateBattleUI(" + jsData + L"); }");
}

void PublishStart(const BattleData& battle, int32_t params) {
    std::wstring myName;
    std::wstring otherName;
    if (battle.myActiveIndex >= 0 &&
        battle.myActiveIndex < static_cast<int32_t>(battle.myPets.size())) {
        myName = EntityLabel(battle.myPets[battle.myActiveIndex]);
    }
    if (battle.otherActiveIndex >= 0 &&
        battle.otherActiveIndex < static_cast<int32_t>(battle.otherPets.size())) {
        otherName = EntityLabel(battle.otherPets[battle.otherActiveIndex]);
    }
    SendJson(L"Bắt đầu chiến đấu", L"{\"battleType\":" + std::to_wstring(params) +
             L",\"escape\":" + std::to_wstring(battle.escape) +
             L",\"my\":\"" + UIBridge::EscapeJsonString(myName) +
             L"\",\"other\":\"" + UIBridge::EscapeJsonString(otherName) + L"\"}");
    SendPrompt(L"Bắt đầu chiến đấu", L"Phe ta " + myName + L" vs Phe địch " + otherName);
}

std::wstring BuildRoundPrompt(const BattleData& next, const BattleRoundData& round) {
    const int32_t params = round.cmdType;
    std::wstring roundPrompt;
    if (params == RoundCommand::Attack) {
        if (round.haveBattle == 1) {
            const std::wstring atkName = EntityLabelBySid(next, round.atkId);
            const std::wstring defName = EntityLabelBySid(next, round.defId);
            const std::wstring skillName = LookupSkillLabel(round.skillId);
            if (round.miss != 0) {
                roundPrompt = defName + L" đã né tránh " + skillName + L" của " + atkName;
            } else {
                roundPrompt = atkName + L" dùng " + skillName + L", HP hiện tại của " + defName +
                              L": " + std::to_wstring(round.defHp);
                if (const BattleEntity* target = FindBattleEntityBySid(next, round.defId)) {
                    roundPrompt += L"/" + std::to_wstring(target->maxHp);
                }
            }
        } else {
            roundPrompt = L"Hiệp này không có đòn tấn công";
        }
        for (const auto& buf : round.bufs) {
            if (!roundPrompt.empty()) roundPrompt += L"; ";
            // defId 为 0 表示"施法者自己"（武甲这类自加状态），提示里别写成"未知妖怪"
            const std::wstring targetName = EntityLabelBySid(next, buf.defId != 0 ? buf.defId : buf.atkId);
            if (buf.addOrRemove == BufDataType::BUF_TYPE_0) {
                roundPrompt += targetName + L" mất trạng thái: " + buf.name;
            } else {
                roundPrompt += targetName + L" thay đổi trạng thái: " + buf.name;
                if (buf.round > 0) roundPrompt += L" (" + std::to_wstring(buf.round) + L" hiệp)";
            }
        }
        if (!round.appends.empty()) {
            if (!roundPrompt.empty()) roundPrompt += L"; ";
            roundPrompt += L"Máy chủ đã cập nhật dữ liệu bổ sung chiến đấu";
        }
    } else if (params == RoundCommand::Switch) {
        // AS3 BattleModel.as:357-360：sid 是离场那只，uniqueid 才是进场那只。
        // 提示里写“谁上场”，不能再拿离场 sid 当上场妖怪的名字。
        const std::wstring leavingName = EntityLabelBySid(next, round.sid);
        const BattleEntity* entering = round.hasSwitchEntity
            ? &round.switchEntity
            : FindBattleEntityByUniqueId(next, round.uniqueId);
        if (entering) {
            roundPrompt = std::wstring(entering->mySpirit ? L"Phe ta" : L"Phe địch") +
                          L" tung ra " + EntityLabel(*entering) + L", " + leavingName + L" rút lui";
        } else {
            roundPrompt = leavingName + L" rút lui";
        }
    } else if (params == RoundCommand::Item) {
        std::wstring itemName = LookupToolName(round.itemId);
        if (itemName.empty()) itemName = L"Vật phẩm " + std::to_wstring(round.itemId);
        roundPrompt = EntityLabelBySid(next, round.atkId) + L" dùng " + itemName +
                      L" lên " + EntityLabelBySid(next, round.defId);
        if (round.hasCatchData) roundPrompt += L", đã nhận dữ liệu thu phục";
    } else if (params == RoundCommand::Availability) {
        roundPrompt = L"Trạng thái thao tác chiến đấu của " + EntityLabelBySid(next, round.atkId) + L": " +
                      (round.avail != 0 ? L"khả dụng" : L"không khả dụng");
    } else if (params == RoundCommand::Restriction) {
        roundPrompt = round.status == 1 ? L"Trận này không thể dùng Bồi Nguyên Kim Đan" :
                      L"Bạn đã dùng 6 lần thuốc, không thể dùng thêm";
    }
    return roundPrompt;
}

void PublishRound(const BattleRoundData& round, bool ppApplied, const std::wstring& roundPrompt) {
    const int32_t params = round.cmdType;
    std::wstring event = L"{\"cmdType\":" + std::to_wstring(params);
    if (params == RoundCommand::Attack) {
        event += L",\"haveBattle\":" + std::to_wstring(round.haveBattle) +
                 L",\"atkId\":" + std::to_wstring(round.atkId) +
                 L",\"skillId\":" + std::to_wstring(round.skillId) +
                 L",\"defId\":" + std::to_wstring(round.defId) +
                 L",\"miss\":" + std::to_wstring(round.miss) +
                 L",\"atkHp\":" + std::to_wstring(round.atkHp) +
                 L",\"defHp\":" + std::to_wstring(round.defHp);
    } else if (params == RoundCommand::Switch) {
        event += L",\"sid\":" + std::to_wstring(round.sid) +
                 L",\"uniqueId\":" + std::to_wstring(round.uniqueId) +
                 L",\"sta\":" + std::to_wstring(round.sta);
    } else if (params == RoundCommand::Item) {
        event += L",\"atkId\":" + std::to_wstring(round.atkId) +
                 L",\"itemId\":" + std::to_wstring(round.itemId) +
                 L",\"defId\":" + std::to_wstring(round.defId) +
                 L",\"param0\":" + std::to_wstring(round.param0) +
                 L",\"param1\":" + std::to_wstring(round.param1);
        if (round.hasCatchData) {
            const BattleCatchData& catchData = round.catchData;
            event += L",\"catchData\":{\"spiritId\":" + std::to_wstring(catchData.spiritId) +
                     L",\"spiritType\":" + std::to_wstring(catchData.spiritType) +
                     L",\"spiritHp\":" + std::to_wstring(catchData.spiritHp) +
                     L",\"spiritAtk\":" + std::to_wstring(catchData.spiritAtk) +
                     L",\"spiritDef\":" + std::to_wstring(catchData.spiritDef) +
                     L",\"spiritMagAtk\":" + std::to_wstring(catchData.spiritMagAtk) +
                     L",\"spiritMagDef\":" + std::to_wstring(catchData.spiritMagDef) +
                     L",\"spiritSpeed\":" + std::to_wstring(catchData.spiritSpeed) +
                     L",\"spiritLevel\":" + std::to_wstring(catchData.spiritLevel) +
                     L",\"spiritSid\":" + std::to_wstring(catchData.spiritSid) +
                     L",\"spiritPackId\":" + std::to_wstring(catchData.spiritPackId) +
                     L",\"spiritSex\":" + std::to_wstring(catchData.spiritSex) +
                     L",\"attackGeniusValue\":" + std::to_wstring(catchData.attackGeniusValue) +
                     L",\"defenceGeniusValue\":" + std::to_wstring(catchData.defenceGeniusValue) +
                     L",\"magicGeniusValue\":" + std::to_wstring(catchData.magicGeniusValue) +
                     L",\"resistanceGeniusValue\":" + std::to_wstring(catchData.resistanceGeniusValue) +
                     L",\"hpGeniusValue\":" + std::to_wstring(catchData.hpGeniusValue) +
                     L",\"speedGeniusValue\":" + std::to_wstring(catchData.speedGeniusValue) + L"}";
        }
    } else if (params == RoundCommand::Availability) {
        event += L",\"atkId\":" + std::to_wstring(round.atkId) +
                 L",\"avail\":" + std::to_wstring(round.avail);
    } else if (params == RoundCommand::Restriction) {
        event += L",\"status\":" + std::to_wstring(round.status);
    }
    if (params == RoundCommand::Attack && round.haveBattle == 1) {
        // 便于排查"PP 没扣"：把本次扣 PP 的目标与结果一起带进日志
        event += L",\"ppSid\":" + std::to_wstring(round.atkId) +
                 L",\"ppSkill\":" + std::to_wstring(round.skillId) +
                 L",\"ppApplied\":" + std::wstring(ppApplied ? L"true" : L"false");
    }
    if (!round.bufs.empty()) {
        event += L",\"bufs\":[";
        for (size_t i = 0; i < round.bufs.size(); ++i) {
            if (i) event += L",";
            const auto& buf = round.bufs[i];
            event += L"{\"bufId\":" + std::to_wstring(buf.bufId) +
                     L",\"addOrRemove\":" + std::to_wstring(buf.addOrRemove) +
                     L",\"atkId\":" + std::to_wstring(buf.atkId) +
                     L",\"defId\":" + std::to_wstring(buf.defId) +
                     L",\"round\":" + std::to_wstring(buf.round) +
                     L",\"param1\":" + std::to_wstring(buf.param1) +
                     L",\"param2\":" + std::to_wstring(buf.param2) +
                     L",\"param3\":" + std::to_wstring(buf.param3) +
                     L",\"param4\":" + std::to_wstring(buf.param4) + L"}";
        }
        event += L"]";
    }
    if (!round.appends.empty()) {
        event += L",\"appends\":[";
        for (size_t i = 0; i < round.appends.size(); ++i) {
            if (i) event += L",";
            const auto& append = round.appends[i];
            event += L"{\"type\":" + std::to_wstring(append.type) +
                     L",\"paramKey\":" + std::to_wstring(append.paramKey) +
                     L",\"paramValue\":" + std::to_wstring(append.paramValue) +
                     L",\"skillId\":" + std::to_wstring(append.skillId) + L"}";
        }
        event += L"]";
    }
    event += L"}";
    const wchar_t* eventType = params == RoundCommand::Switch ? L"Đổi Yêu quái" :
                                (params == RoundCommand::Item ? L"Dùng vật phẩm" : (params == RoundCommand::Restriction ? L"Hạn chế chiến đấu" : L"Hiệp"));
    SendJson(eventType, event);
    SendPrompt(eventType, roundPrompt);
}

}  // namespace BattlePacket
