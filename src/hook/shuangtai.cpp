#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "battle_six.h"
#include "hook_shared.h"
#include "managed_thread.h"
#include "packet_builder.h"
#include "wpe_hook_internal.h"
#include "packet_parser.h"
#include "packet_protocol.h"
#include "shuangtai.h"
#include "shuangtai_internal.h"
#include "ui_bridge.h"
#include "activity_actions.h"
#include "packet_io.h"
#include "battle_packets.h"
#include "app_host.h"
#include "wpe_hook_internal.h"

// ============================================================================
// 双台谷刷级功能实现 - 异步状态机模式
// ============================================================================

// 全局状态机实例
ShuangTaiAutoBattle g_shuangtaiAuto;
// UI/响应/延迟线程共享主宠列表；入口与回调串行化，旧 run 不能恢复新 run 的状态。
static std::mutex g_shuangTaiMutex;
static unsigned long long g_shuangTaiGeneration = 0;
static bool g_shuangTaiOwnsBattleBlock = false;

// ========== 工具函数 ==========

uint32_t GetHighestPowerSkillId(uint32_t spiritId) {
    // 先取快照：monster->skills 是指向列表元素的指针，直接指进全局表会被收包线程改掉。
    const MonsterData snapshot = SnapshotMonsterData();
    const MonsterItem* monster = nullptr;
    for (const auto& m : snapshot.monsters) {
        if (static_cast<uint32_t>(m.id) == spiritId) {
            monster = &m;
            break;
        }
    }
    
    if (!monster || monster->skills.empty()) {
        return 0;
    }
    
    int maxPower = -1;
    uint32_t bestSkillId = 0;
    
    for (const auto& skill : monster->skills) {
        int power = GetSkillPower(skill.id, 0);
        
        if (power > maxPower && power > 0) {
            maxPower = power;
            bestSkillId = skill.id;
        }
    }
    
    return bestSkillId;
}

// ========== ShuangTaiAutoBattle 类实现 ==========

ShuangTaiAutoBattle::ShuangTaiAutoBattle()
    : m_running(false)
    , m_state(ShuangTaiState::IDLE)
    , m_blockBattle(false)
    , m_petIndex(0)
    , m_attackRound(0)
    , m_mainPetId(0)
    , m_mainPetSkillId(0)
    , m_totalRounds(0) {
}

bool ShuangTaiAutoBattle::Start(bool blockBattle) {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    if (m_running) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc đang chạy");
        return false;
    }

    if (GetLastGameSocket() == 0) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Chưa kết nối đến máy chủ trò chơi");
        return false;
    }
    
    // 检查妖怪背包数据
    const size_t monsterCount = SnapshotMonsterData().monsters.size();
    if (monsterCount == 0) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Vui lòng bấm nút Tra cứu trước");
        return false;
    }
    
    // 检查妖怪数量（至少需要2只）
    if (monsterCount < 2) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Cần ít nhất 2 Yêu quái");
        return false;
    }
    
    // 初始化宠物数据
    if (!InitializePetData()) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Không thể lấy kỹ năng pet chính");
        return false;
    }
    
    m_blockBattle = blockBattle;
    g_shuangTaiOwnsBattleBlock = blockBattle && !g_blockBattle.exchange(true);
    ++g_shuangTaiGeneration;
    m_stopRequested = false;
    m_totalRounds = 0;
    m_roundActionPending = false;
    m_running = true;
    
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Bắt đầu chạy, tổng " + 
        std::to_wstring(monsterCount) + L" Yêu quái...");
    
    // 开始流程：发送初始化封包
    SendInitPacket();
    
    return true;
}

void ShuangTaiAutoBattle::RequestStop() {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    if (!m_running) {
        UIBridge::Instance().ExecuteJS(L"if(window.setShuangTaiRunning) { window.setShuangTaiRunning(false); }");
        return;
    }

    const ShuangTaiState currentState = m_state.load();
    const bool inActiveBattle =
        currentState == ShuangTaiState::IN_BATTLE ||
        currentState == ShuangTaiState::SWITCHING_PETS ||
        currentState == ShuangTaiState::ATTACKING ||
        currentState == ShuangTaiState::ENDING_BATTLE;
    if (!inActiveBattle) {
        // 还没真正进入战斗（初始化/跳层/入战/断线）：不会有 BATTLE_END 回包，
        // 必须立刻停机并归还 g_blockBattle，否则 m_running 和屏蔽战斗会永久锁死。
        ++g_shuangTaiGeneration;
        m_stopRequested = false;
        if (g_shuangTaiOwnsBattleBlock) g_blockBattle = false;
        g_shuangTaiOwnsBattleBlock = false;
        m_blockBattle = false;
        UpdateState(ShuangTaiState::STOPPED);
        m_running = false;
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đã dừng");
        UIBridge::Instance().ExecuteJS(L"if(window.setShuangTaiRunning) { window.setShuangTaiRunning(false); }");
        return;
    }

    // 战斗进行中：标记待停，等当前回合/战斗结束再收尾；若用户再次点击停止则强制停机兜底。
    if (m_stopRequested.load()) {
        ++g_shuangTaiGeneration;
        m_stopRequested = false;
        if (g_shuangTaiOwnsBattleBlock) g_blockBattle = false;
        g_shuangTaiOwnsBattleBlock = false;
        m_blockBattle = false;
        UpdateState(ShuangTaiState::STOPPED);
        m_running = false;
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đã dừng cưỡng bức");
        UIBridge::Instance().ExecuteJS(L"if(window.setShuangTaiRunning) { window.setShuangTaiRunning(false); }");
        return;
    }

    m_stopRequested = true;
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Sẽ dừng sau khi xong lượt này (bấm Dừng lần nữa để dừng ngay)...");
}

bool ShuangTaiAutoBattle::InitializePetData() {
    const MonsterData snapshot = SnapshotMonsterData();
    if (snapshot.monsters.empty()) {
        return false;
    }

    // 获取最后一只妖怪作为主宠
    m_mainPetId = snapshot.monsters.back().id;
    
    // 获取所有妖怪ID（包括主宠，都需要切换上场获得经验）
    // 第一只已出战不需要切换，所以 m_petIds 包含第2只到最后一只（主宠）
    m_petIds.clear();
    for (size_t i = 1; i < snapshot.monsters.size(); i++) {
        m_petIds.push_back(snapshot.monsters[i].id);
    }
    
    // 获取主宠最高威力技能及其PP值
    const MonsterItem* monster = nullptr;
    for (const auto& m : snapshot.monsters) {
        if (static_cast<uint32_t>(m.id) == m_mainPetId) {
            monster = &m;
            break;
        }
    }
    
    if (!monster || monster->skills.empty()) {
        return false;
    }
    
    // 查找威力最高的技能
    int maxPower = -1;
    int bestSkillIndex = -1;
    
    for (size_t i = 0; i < monster->skills.size(); i++) {
        const auto& skill = monster->skills[i];
        int power = GetSkillPower(skill.id, 0);
        
        if (power > maxPower && power > 0) {
            maxPower = power;
            bestSkillIndex = static_cast<int>(i);
        }
    }
    
    if (bestSkillIndex < 0) {
        return false;
    }
    
    m_mainPetSkillId = monster->skills[bestSkillIndex].id;
    m_mainPetSkillPP = monster->skills[bestSkillIndex].maxPp;
    
    // 设置最大攻击次数为技能PP值
    m_maxAttackCount = m_mainPetSkillPP > 0 ? m_mainPetSkillPP : 8;
    
    return m_mainPetSkillId != 0;
}

void ShuangTaiAutoBattle::UpdateState(ShuangTaiState newState) {
    m_state = newState;
}

// ========== 封包发送方法 ==========

void ShuangTaiAutoBattle::SendInitPacket() {
    if (!m_running) return;
    
    UpdateState(ShuangTaiState::INITIALIZING);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đang gửi gói khởi tạo...");
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::INIT_SEND)
        .SetParams(1)
        .Build();
    SendPacketBytes(packet);
    
    // 延迟后发送跳层封包
    struct DelayedData { ShuangTaiAutoBattle* self; unsigned long long generation; };
    DelayedData* data = new DelayedData{this, g_shuangTaiGeneration};
    
    HANDLE hThread = CreateManagedThread(nullptr, 0, [](LPVOID lpParam) -> DWORD {
        auto* d = static_cast<DelayedData*>(lpParam);
        // SleepCancellable 返回 false = 退出流程已经 RequestStopAll，
        // 此时再发一个跳层包只会把「正在关停」变成「刚发完包又收到回包」。
        const bool awake = ManagedThread::SleepCancellable(300);
        std::lock_guard<std::mutex> callbackLock(g_shuangTaiMutex);
        if (awake && d->generation == g_shuangTaiGeneration && d->self->IsRunning()) {
            d->self->SendJumpLayerPacket();
        }
        delete d;
        return 0;
    }, data, 0, nullptr, L"shuangtai_after_init");
    
    if (hThread) CloseHandle(hThread);
    else delete data;
}

void ShuangTaiAutoBattle::SendJumpLayerPacket() {
    if (!m_running) return;
    
    UpdateState(ShuangTaiState::JUMPING_LAYER);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đang nhảy đến tầng 1...");
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::JUMP_LAYER_SEND)
        .SetParams(2)
        .WriteInt32(1)  // 第一层
        .Build();
    SendPacketBytes(packet);
    
    // 延迟后发送进入战斗封包
    struct DelayedData { ShuangTaiAutoBattle* self; unsigned long long generation; };
    DelayedData* data = new DelayedData{this, g_shuangTaiGeneration};
    
    HANDLE hThread = CreateManagedThread(nullptr, 0, [](LPVOID lpParam) -> DWORD {
        auto* d = static_cast<DelayedData*>(lpParam);
        const bool awake = ManagedThread::SleepCancellable(300);
        std::lock_guard<std::mutex> callbackLock(g_shuangTaiMutex);
        if (awake && d->generation == g_shuangTaiGeneration && d->self->IsRunning()) {
            d->self->SendEnterBattlePacket();
        }
        delete d;
        return 0;
    }, data, 0, nullptr, L"shuangtai_after_jump");
    
    if (hThread) CloseHandle(hThread);
    else delete data;
}

void ShuangTaiAutoBattle::SendEnterBattlePacket() {
    if (!m_running) return;
    
    UpdateState(ShuangTaiState::ENTERING_BATTLE);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đang vào trận...");
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::ENTER_BATTLE_SEND)
        .SetParams(0)
        .Build();
    SendPacketBytes(packet);
    
    // 战斗开始响应由 OnBattleStartResponse 处理
}

void ShuangTaiAutoBattle::SendBattleOp1Packet() {
    if (!m_running) return;
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::BATTLE_OP1_SEND)
        .SetParams(0)
        .Build();
    SendPacketBytes(packet);
}

void ShuangTaiAutoBattle::SendSwitchPetPacket() {
    if (!m_running || m_petIndex >= static_cast<int>(m_petIds.size())) return;
    
    UpdateState(ShuangTaiState::SWITCHING_PETS);
    
    uint32_t uniqueId = m_petIds[m_petIndex];
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đổi pet " + 
        std::to_wstring(m_petIndex + 1) + L"/" + std::to_wstring(m_petIds.size()) + L"...");
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::USER_OP_SEND)
        .SetParams(1)  // 切换精灵操作
        .WriteInt32(uniqueId)
        .Build();
    SendPacketBytes(packet);
    m_roundActionPending = true;

    // 切换宠物响应由 OnBattleRoundResultResponse 处理
}

void ShuangTaiAutoBattle::SendSkillAttackPacket() {
    if (!m_running) return;
    
    UpdateState(ShuangTaiState::ATTACKING);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Pet chính tấn công " + 
        std::to_wstring(m_attackRound + 1) + L"/" + std::to_wstring(m_maxAttackCount.load()) + L"...");

    int targetSid = 0;
    const BattleData battleData = PacketParser::GetCurrentBattleSnapshot();
    if (battleData.otherActiveIndex >= 0 &&
        battleData.otherActiveIndex < static_cast<int>(battleData.otherPets.size())) {
        targetSid = battleData.otherPets[battleData.otherActiveIndex].sid;
    }
    if (targetSid <= 0) {
        targetSid = 2;
    }
    
    auto packet = PacketBuilder()
        .SetOpcode(ShuangTai::USER_OP_SEND)
        .SetParams(0)  // 技能攻击操作
        .WriteInt32(targetSid)  // 目标 sid
        .WriteInt32(m_mainPetSkillId)
        .Build();
    SendPacketBytes(packet);
    m_roundActionPending = true;

    // 技能攻击响应由 OnBattleRoundResultResponse 处理
}

void ShuangTaiAutoBattle::SendBattleEndPacket() {
    if (!m_running) return;
    
    UpdateState(ShuangTaiState::ENDING_BATTLE);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đang gửi gói kết thúc trận...");
    
    // AS3 clears a normal battle with OP_GATEWAY_BATTLE_END (1186323).
    if (!SendNormalBattleEndPacket()) {
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Gửi xác nhận kết thúc trận thất bại");
    }
    
    // 战斗结束响应由 OnBattleEndResponse 处理
}

// ========== 状态转换方法 ==========

bool ShuangTaiAutoBattle::SwitchToNextPet() {
    if (m_petIndex < static_cast<int>(m_petIds.size())) {
        // 还有宠物需要切换
        SendSwitchPetPacket();
        return true;
    } else {
        // 所有宠物已切换完毕，开始主宠攻击
        m_attackRound = 0;
        SendSkillAttackPacket();
        return false;
    }
}

void ShuangTaiAutoBattle::StartNewRound() {
    // 重置回合状态
    // 注意：petIndex 会在 OnBattleStartResponse 中初始化
    m_attackRound = 0;
    
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Bắt đầu lượt " + 
        std::to_wstring(m_totalRounds + 1) + L"...");
    
    // 发送初始化封包开始新一轮
    SendInitPacket();
}

// ========== 响应处理方法 ==========

void ShuangTaiAutoBattle::OnBattleStartResponse(const GamePacket& packet) {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    (void)packet;
    if (!m_running) return;

    UpdateState(ShuangTaiState::IN_BATTLE);
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Bắt đầu chiến đấu, đang chờ lượt đánh...");

    // m_petIds 包含第2只到最后一只（主宠）
    // 第一只妖怪已自动出战，从 m_petIds[0]（第2只）开始切换
    m_petIndex = 0;
    m_attackRound = 0;
    m_roundActionPending = false;

    // AS3 BattleControl.onSpiritEnterOver: send READY (1186049), then wait for
    // BATTLE_ROUND_START before any USER_OP. Switching here races the first round.
    SendBattleOp1Packet();
}

void ShuangTaiAutoBattle::OnBattleRoundStartResponse() {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    if (!m_running) return;
    if (m_roundActionPending.load()) return;

    const ShuangTaiState currentState = m_state.load();

    auto delayCall = [](ShuangTaiAutoBattle* self, int action) {
        struct DelayedData {
            ShuangTaiAutoBattle* self;
            int action;
            unsigned long long generation;
        };
        DelayedData* data = new DelayedData{self, action, g_shuangTaiGeneration};
        HANDLE hThread = CreateManagedThread(nullptr, 0, [](LPVOID lpParam) -> DWORD {
            auto* d = static_cast<DelayedData*>(lpParam);
            const bool awake = ManagedThread::SleepCancellable(300);
            std::lock_guard<std::mutex> callbackLock(g_shuangTaiMutex);
            if (awake && d->generation == g_shuangTaiGeneration && d->self->IsRunning() &&
                !d->self->m_roundActionPending.load()) {
                if (d->action == 0) {
                    d->self->SwitchToNextPet();
                } else if (d->action == 1) {
                    d->self->SendSkillAttackPacket();
                } else {
                    d->self->SendBattleEndPacket();
                }
            }
            delete d;
            return 0;
        }, data, 0, nullptr, L"shuangtai_round_action");
        if (hThread) CloseHandle(hThread);
        else delete data;
    };

    if (currentState == ShuangTaiState::IN_BATTLE ||
        currentState == ShuangTaiState::SWITCHING_PETS) {
        delayCall(this, 0);
        return;
    }

    if (currentState == ShuangTaiState::ATTACKING) {
        m_attackRound++;
        if (m_attackRound < m_maxAttackCount.load()) {
            delayCall(this, 1);
        } else {
            delayCall(this, 2);
        }
    }
}

void ShuangTaiAutoBattle::OnBattleRoundResultResponse(const GamePacket& packet) {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    if (!m_running) return;

    // packet.params 表示 cmdType
    // 0 = 普通攻击, 1 = 切换宠物, 2 = 使用道具, 3 = 逃跑
    int cmdType = static_cast<int>(packet.params);

    // AS3 onBattlePlayOver: send PLAY_OVER (1186056) after the round result,
    // then wait for the next BATTLE_ROUND_START before the next USER_OP.
    auto ackPacket = PacketBuilder()
        .SetOpcode(ShuangTai::BATTLE_OP2_SEND)
        .SetParams(0)
        .Build();
    SendPacketBytes(ackPacket);
    m_roundActionPending = false;

    if (cmdType == 1 && m_state.load() == ShuangTaiState::SWITCHING_PETS) {
        m_petIndex++;
    }
}

void ShuangTaiAutoBattle::OnBattleEndResponse(const GamePacket& packet) {
    std::lock_guard<std::mutex> lock(g_shuangTaiMutex);
    if (!m_running) return;
    (void)packet;
    m_roundActionPending = false;

    m_totalRounds++;
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Lượt " + 
        std::to_wstring(m_totalRounds) + L" hoàn tất");
    
    // 检查是否请求停止
    if (m_stopRequested) {
        ++g_shuangTaiGeneration;
        m_stopRequested = false;
        if (g_shuangTaiOwnsBattleBlock) g_blockBattle = false;
        g_shuangTaiOwnsBattleBlock = false;
        m_blockBattle = false;
        UpdateState(ShuangTaiState::STOPPED);
        m_running = false;
        UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Đã xong " + 
            std::to_wstring(m_totalRounds) + L" lượt, đã dừng");
        UIBridge::Instance().ExecuteJS(L"if(window.setShuangTaiRunning) { window.setShuangTaiRunning(false); }");
        return;
    }
    
    UIBridge::Instance().UpdateHelperText(L"Luyện cấp Song Đài Cốc: Lượt " + 
        std::to_wstring(m_totalRounds) + L" hoàn tất, chuẩn bị lượt tiếp...");
    
    // 延迟后开始新一轮
    struct DelayedData { ShuangTaiAutoBattle* self; unsigned long long generation; };
    DelayedData* data = new DelayedData{this, g_shuangTaiGeneration};
    
    HANDLE hThread = CreateManagedThread(nullptr, 0, [](LPVOID lpParam) -> DWORD {
        auto* d = static_cast<DelayedData*>(lpParam);
        const bool awake = ManagedThread::SleepCancellable(300);
        std::lock_guard<std::mutex> callbackLock(g_shuangTaiMutex);
        if (awake && d->generation == g_shuangTaiGeneration && d->self->IsRunning()) {
            d->self->StartNewRound();
        }
        delete d;
        return 0;
    }, data, 0, nullptr, L"shuangtai_next_round");
    
    if (hThread) CloseHandle(hThread);
    else delete data;
}

// ========== 外部接口函数 ==========

BOOL StartOneKeyShuangTaiPacket(bool blockBattle) {
    return g_shuangtaiAuto.Start(blockBattle) ? TRUE : FALSE;
}

void StopShuangTai() {
    g_shuangtaiAuto.RequestStop();
}

// 查询相关的全局变量（用于异步查询）
std::atomic<bool> g_shuangtaiWaitingForMonsterData{false};

BOOL QueryShuangTaiMonsters() {
    UIBridge::Instance().UpdateHelperText(L"Song Đài Cốc: Đang tra cứu dữ liệu Yêu quái...");
    
    // 每次都重新查询，确保获取最新的妖怪背包数据
    g_shuangtaiWaitingForMonsterData = true;
    
    if (!SendQueryMonsterPacket()) {
        g_shuangtaiWaitingForMonsterData = false;
        UIBridge::Instance().UpdateHelperText(L"Song Đài Cốc: Tra cứu thất bại, vui lòng vào trò chơi trước");
        return FALSE;
    }
    
    return TRUE;
}

void UpdateShuangTaiUIFromMonsterData() {
    // 检查妖怪数量
    const MonsterData snapshot = SnapshotMonsterData();
    const size_t petCount = snapshot.monsters.size();
    const bool isRunning = g_shuangtaiAuto.IsRunning();
    if (petCount < 2) {
        std::wstring jsScript = L"if(window.updateShuangTaiUI) { window.updateShuangTaiUI('";
        jsScript += UIBridge::EscapeJsonString(L"Cần ít nhất 2 Yêu quái");
        jsScript += L"', '";
        jsScript += UIBridge::EscapeJsonString(L"Không khả dụng");
        jsScript += L"', " + std::to_wstring(petCount) + L", false, " + (isRunning ? L"true" : L"false") + L"); }";
        if (g_hWnd) {
            UIBridge::Instance().ExecuteJS(jsScript);
        }
        UIBridge::Instance().UpdateHelperText(L"Song Đài Cốc: Cần ít nhất 2 Yêu quái, hiện chỉ có " + std::to_wstring(petCount) + L" con");
        return;
    }
    
    // 获取最后一只妖怪信息（主宠）
    const auto& mainPet = snapshot.monsters.back();
    std::wstring petName = mainPet.name;
    
    // 获取最高威力技能名称
    const uint32_t bestSkillId = GetHighestPowerSkillId(mainPet.id);
    std::wstring skillName = L"Không có kỹ năng tấn công";
    for (const auto& skill : mainPet.skills) {
        if (static_cast<uint32_t>(skill.id) == bestSkillId) {
            skillName = skill.name;
            break;
        }
    }
    const bool canStart = (bestSkillId != 0);
    
    // 封包/配置字符串拼进 JS 前必须经 EscapeJsonString 转义，避免引号/反斜杠破坏脚本。
    std::wstring jsScript = L"if(window.updateShuangTaiUI) { window.updateShuangTaiUI('" 
        + UIBridge::EscapeJsonString(petName) + L"', '"
        + UIBridge::EscapeJsonString(skillName) + L"', "
        + std::to_wstring(petCount) + L", "
        + (canStart ? L"true" : L"false") + L", "
        + (isRunning ? L"true" : L"false") + L"); }";
    
    if (g_hWnd) {
        UIBridge::Instance().ExecuteJS(jsScript);
    }
    
    UIBridge::Instance().UpdateHelperText(L"Song Đài Cốc: Đã đọc " + std::to_wstring(petCount) + L" Yêu quái, pet chính: " + petName);
}

// ========== 响应处理函数（注册到 ResponseDispatcher）==========

void ProcessShuangTaiBattleStartResponse(const GamePacket& packet) {
    g_shuangtaiAuto.OnBattleStartResponse(packet);
}

void ProcessShuangTaiBattleRoundStartResponse(const GamePacket& packet) {
    (void)packet;
    g_shuangtaiAuto.OnBattleRoundStartResponse();
}

void ProcessShuangTaiBattleRoundResultResponse(const GamePacket& packet) {
    g_shuangtaiAuto.OnBattleRoundResultResponse(packet);
}

void ProcessShuangTaiBattleEndResponse(const GamePacket& packet) {
    g_shuangtaiAuto.OnBattleEndResponse(packet);
}
