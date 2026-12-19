#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "activity_actions.h"
#include "scene_protocol.h"
#include "hook_shared.h"
#include "packet_builder.h"
#include "packet_parser.h"
#include "ui_bridge.h"

namespace {
// 采集线程与回包处理器共享，其他活动不应读写这些实现状态。
std::atomic<bool> g_collectFinished{false};
std::atomic<bool> g_collectAutoMode{false};
std::atomic<int> g_collectStatus{0};
}

// ============================================================================
// 一键采集实现
// ============================================================================

/** 采集物品数据结构 */

struct CollectItemData {

    const wchar_t* name;   ///< 物品名称

    uint32_t mapId;        ///< 地图ID

    uint32_t stuffId;      ///< 物品ID

    int maxCount;          ///< 最大采集次数

};

/** 采集物品列表（按易语言代码顺序）

 * 

 * 封包编码规则（重要！）：

 * - 封包中所有数值字段都是小端序存储

 * - 例如：封包 A10F0000 小端序解读 = 0x00000FA1 = 4001

 * - 例如：封包 F6930400 小端序解读 = 0x000493F6 = 299254

 * - 构造封包时，数值需要以小端序写入

 */

static const CollectItemData COLLECT_ITEMS[] = {

    // 名称        mapId    stuffId   次数

    // stuffId 从易语言封包解析：小端序读取

    // 例如：FC930400 → 0x000493FC = 300028

    {L"Thượng Thanh Bảo Ngọc", 4001,  300022,  3},   // F6930400 → 0x000493F6 (易语言代码改为3次)

    {L"Thiên Địa Linh Khí", 6002,  300028,  2},   // FC930400 → 0x000493FC (易语言代码改为2次)
    {L"Hỏa Vân Nham",   8001,  300019,  3},   // F3930400 → 0x000493F3
    {L"Thiên Niên Hồng Mộc", 2004,  300016,  3},   // F0930400 → 0x000493F0
    {L"Viễn Cổ Thanh Tùng", 4002,  300017,  3},   // F1930400 → 0x000493F1
    {L"Tinh Lam Thạch",   9002,  300021,  5},   // F5930400 → 0x000493F5, mapId 0x232A=9002 (小端序: 2A23)
    {L"Tùng Lục Thạch",   5001,  300025,  5},   // F9930400 → 0x000493F9
    {L"Băng Sương Nham",   3004,  300018,  4},   // F2930400 → 0x000493F2, mapId 0x0BBC=3004 (小端序: BC0B)
    {L"Huyễn Ảnh Thạch",   2101,  300015,  4},   // EF930400 → 0x000493EF (结束用FF93)
    {L"Băng Tinh Sa",   3004,  300023,  5},   // F7930400 → 0x000493F7, mapId 0x0BBC=3004 (小端序: BC0B)
    {L"Thiên Cương Thạch",   6002,  300020,  4},   // F4930400 → 0x000493F4
    {L"Mao Sơn Ngọc",   7001,  300024,  5},   // F8930400 → 0x000493F8, mapId 0x1B59=7001 (小端序: 591B)
    {L"Thần Minh Quả",   6003,  300030,  5},   // FE930400 → 0x000493FE (改为5次)
    {L"Chu Sa Thạch",   9002,  300026,  5},   // FA930400 → 0x000493FA, mapId 0x232A=9002
    {L"Thanh Kim Thạch",   9002,  300027,  5},   // FB930400 → 0x000493FB, mapId 0x232A=9002
    {L"Trứng Tọa Kỵ",   2003,  0,      0},    // 特殊处理

};

static const int COLLECT_ITEM_COUNT = sizeof(COLLECT_ITEMS) / sizeof(COLLECT_ITEMS[0]);

/** 采集单个物品 */
static BOOL CollectSingleItem(const CollectItemData& item) {
    if (ManagedThread::StopRequested()) return FALSE;
    // 1. 跳转地图封包: Opcode 1184313, Params=mapId
    auto mapPacket = PacketBuilder()
        .SetOpcode(Opcode::ENTER_SCENE_SEND)
        .SetParams(static_cast<uint32_t>(item.mapId))
        .Build();

    if (!SendPacket(g_LastGameSocket, mapPacket.data(), static_cast<DWORD>(mapPacket.size()))) {
        return FALSE;
    }
    if (!ManagedThread::SleepCancellable(400)) return FALSE;

    // 2. 第二个封包: Opcode 1184319
    auto packet2 = PacketBuilder()
        .SetOpcode(1184319)
        .SetParams(0)
        .Build();

    if (!SendPacket(g_LastGameSocket, packet2.data(), static_cast<DWORD>(packet2.size()))) {
        return FALSE;
    }
    if (!ManagedThread::SleepCancellable(265)) return FALSE;

    // 3. 第三个封包: Opcode 1184798
    auto packet3 = PacketBuilder()
        .SetOpcode(1184798)
        .SetParams(0)
        .Build();

    if (!SendPacket(g_LastGameSocket, packet3.data(), static_cast<DWORD>(packet3.size()))) {
        return FALSE;
    }
    if (!ManagedThread::SleepCancellable(265)) return FALSE;

    // 循环采集（基于响应包判断完成）
    bool allConfirmed = true;
    for (int i = 0; i < item.maxCount; i++) {
        // 重置采集状态
        g_collectStatus = 0;
        g_collectFinished = false;
        
        // 4. 开始采集封包: Params=1, Body=stuffId
        auto startPacket = PacketBuilder()
            .SetOpcode(Opcode::COLLECT_STATUS_SEND)
            .SetParams(1)
            .WriteInt32(item.stuffId)
            .Build();

        if (!SendPacket(g_LastGameSocket, startPacket.data(), static_cast<DWORD>(startPacket.size()))) {
            return FALSE;
        }

        // 更新提示（使用宽字符串，显示地图名称）
        std::wstring mapName = GetMapName(item.mapId);
        std::wstring msg = L"Đang thu thập: ";
        msg.append(item.name);
        msg.append(L" (");
        msg.append(mapName.empty() ? L"Bản đồ không rõ" : mapName);
        msg.append(L", ");
        msg.append(std::to_wstring(i + 1));
        msg.append(L"/");
        msg.append(std::to_wstring(item.maxCount));
        msg.append(L")");
        UIBridge::Instance().UpdateHelperText(msg);

        // 等待服务端返回 statusid=1（开始采集动画）
        // 超时设置：最多等待 3 秒
        int waitCount = 0;
        while (g_collectStatus == 0 && waitCount < 30) {
            if (!ManagedThread::SleepCancellable(100)) return FALSE;
            ++waitCount;
        }
        const int startStatus = g_collectStatus.load();
        if (startStatus == -1) {
            UIBridge::Instance().UpdateHelperText(std::wstring(item.name) + L": Đã hết lượt thu thập hôm nay");
            return FALSE;
        }
        if (startStatus == -2) {
            UIBridge::Instance().UpdateHelperText(std::wstring(item.name) + L": Chưa trang bị công cụ thu thập");
            return FALSE;
        }
        // 不重置完成标志：开始与完成通知可能在同一次等待间隔内相继到达。
        // 即使开始通知缺失，也保留原有完成等待及收尾操作。
        waitCount = 0;
        while (!g_collectFinished && waitCount < 150) {
            if (!ManagedThread::SleepCancellable(100)) return FALSE;
            ++waitCount;
        }
        if (ManagedThread::StopRequested()) return FALSE;
        const int finalStatus = g_collectStatus.load();

        // 5. 结束采集封包: Params=2, Body=stuffId
        // 以前这里是手搓的 16 字节数组（Magic/Length/Opcode 逐字节写死），
        // 与 PacketBuilder 的编码规则完全一致，改成构造器避免两处各维护一份布局。
        const auto endPacket = PacketBuilder()
            .SetOpcode(Opcode::COLLECT_STATUS_SEND)
            .SetParams(2)
            .WriteInt32(item.stuffId)
            .Build();

        if (!SendPacket(g_LastGameSocket, endPacket.data(), static_cast<DWORD>(endPacket.size()))) {
            return FALSE;
        }

        // 保留原有收尾及后续次数；超时只影响本地结果，不额外重试。
        if (finalStatus == 3 || g_collectStatus == 3) break;
        if (!g_collectFinished.load()) allConfirmed = false;
        if (!ManagedThread::SleepCancellable(300)) return FALSE;
    }
    return allConfirmed;
}

/** 处理坐骑蛋采集 */
static BOOL CollectMountEgg() {
    bool allSent = true;
    // 坐骑蛋需要特殊处理：拾取场景中的坐骑蛋
    // 封包格式：所有数值都是小端序
    
    // 1. 跳转到地图 2003: 封包 4453000039121200D3070000
    // mapId 2003 = 0x000007D3，小端序写入: D3 07 00 00
    BYTE mapPacket[12];
    memset(mapPacket, 0, sizeof(mapPacket));
    mapPacket[0] = 0x44;  // Magic: "SD"
    mapPacket[1] = 0x53;
    mapPacket[2] = 0x00;  // Length: 0 (小端序)
    mapPacket[3] = 0x00;
    mapPacket[4] = 0x39;  // Opcode: 1184313 小端序 (0x00121239)
    mapPacket[5] = 0x12;
    mapPacket[6] = 0x12;
    mapPacket[7] = 0x00;
    mapPacket[8] = 0xD3;  // mapId: 2003 小端序
    mapPacket[9] = 0x07;
    mapPacket[10] = 0x00;
    mapPacket[11] = 0x00;
    if (!SendPacket(g_LastGameSocket, mapPacket, 12)) allSent = false;
    if (!ManagedThread::SleepCancellable(300)) return FALSE;

    // 2. 发送拾取封包: 44530800001912007952000000000000
    // Opcode 1185792 = 0x00121900，小端序: 00 19 12 00
    // Params 21089 = 0x00005279，小端序: 79 52 00 00
    BYTE packet[20];
    memset(packet, 0, sizeof(packet));
    packet[0] = 0x44;  // Magic: "SD"
    packet[1] = 0x53;
    packet[2] = 0x08;  // Length: 8 (小端序)
    packet[3] = 0x00;
    packet[4] = 0x00;  // Opcode: 1185792 小端序 (0x00121900)
    packet[5] = 0x19;
    packet[6] = 0x12;
    packet[7] = 0x00;
    packet[8] = 0x79;  // Params: 21089 小端序
    packet[9] = 0x52;
    packet[10] = 0x00;
    packet[11] = 0x00;
    packet[12] = 0x00;  // Body: 8字节填充
    packet[13] = 0x00;
    packet[14] = 0x00;
    packet[15] = 0x00;
    packet[16] = 0x00;
    packet[17] = 0x00;
    packet[18] = 0x00;
    packet[19] = 0x00;
    if (!SendPacket(g_LastGameSocket, packet, 20)) allSent = false;
    if (!ManagedThread::SleepCancellable(400)) return FALSE;

    // 3. 跳转到地图 10969: 封包 4453000039121200F92A0000
    // mapId 10969 = 0x00002AF9，小端序: F9 2A 00 00
    mapPacket[8] = 0xF9;
    mapPacket[9] = 0x2A;
    mapPacket[10] = 0x00;
    mapPacket[11] = 0x00;
    if (!SendPacket(g_LastGameSocket, mapPacket, 12)) allSent = false;
    if (!ManagedThread::SleepCancellable(300)) return FALSE;

    // 4. 发送拾取封包: Params 41220 = 0x0000A104
    packet[8] = 0x04;  // Params: 41220 小端序
    packet[9] = 0xA1;
    packet[10] = 0x00;
    packet[11] = 0x00;
    if (!SendPacket(g_LastGameSocket, packet, 20)) allSent = false;
    if (!ManagedThread::SleepCancellable(400)) return FALSE;

    // 5. 跳转到地图 4103: 封包 4453000039121200A20F0000
    // mapId 4103 = 0x00001007，小端序: 07 10 00 00
    // 但易语言是 A20F，即 mapId 0x00000FA2 = 4002？让我重新分析
    // A2 0F 小端序 = 0x0FA2 = 4002
    mapPacket[8] = 0xA2;
    mapPacket[9] = 0x0F;
    mapPacket[10] = 0x00;
    mapPacket[11] = 0x00;
    if (!SendPacket(g_LastGameSocket, mapPacket, 12)) allSent = false;
    if (!ManagedThread::SleepCancellable(300)) return FALSE;

    // 6. 发送拾取封包
    if (!SendPacket(g_LastGameSocket, packet, 20)) allSent = false;
    if (!ManagedThread::SleepCancellable(400)) return FALSE;

    // 7. 跳转到地图 10004: 封包 445300003912120014270000
    // mapId 10004 = 0x00002714，小端序: 14 27 00 00
    mapPacket[8] = 0x14;
    mapPacket[9] = 0x27;
    mapPacket[10] = 0x00;
    mapPacket[11] = 0x00;
    if (!SendPacket(g_LastGameSocket, mapPacket, 12)) allSent = false;
    if (!ManagedThread::SleepCancellable(300)) return FALSE;

    // 8. 发送拾取封包
    if (!SendPacket(g_LastGameSocket, packet, 20)) allSent = false;
    if (!ManagedThread::SleepCancellable(400)) return FALSE;

    return allSent;
}

/** 采集线程函数 */
static DWORD WINAPI CollectThreadProc(LPVOID lpParam) {
    DWORD flags = *(DWORD*)lpParam;
    delete (DWORD*)lpParam;
    
    struct CollectGuard { ~CollectGuard() { g_collectAutoMode = false; } } collectGuard;
    bool allConfirmed = true;
    bool hasUnconfirmedEgg = false;
    UIBridge::Instance().UpdateHelperText(L"Bắt đầu Thu thập nhanh...");
    
    // 按照标志位采集
    for (int i = 0; i < COLLECT_ITEM_COUNT; i++) {
        if (ManagedThread::StopRequested()) {
            break;
        }
        if (!(flags & (1 << i))) {
            continue;  // 未选中，跳过
        }
        
        const CollectItemData& item = COLLECT_ITEMS[i];
        
        if (item.maxCount == 0) {
            const bool sent = CollectMountEgg();
            if (ManagedThread::StopRequested()) return 0;
            allConfirmed = false;
            hasUnconfirmedEgg = sent;
            UIBridge::Instance().UpdateHelperText(sent ? L"Đã gửi yêu cầu nhặt, chưa xác nhận kết quả" : L"Yêu cầu nhặt Trứng Tọa Kỵ chưa gửi hết");
        } else {
            const bool confirmed = CollectSingleItem(item);
            if (ManagedThread::StopRequested()) return 0;
            allConfirmed = allConfirmed && confirmed;
            UIBridge::Instance().UpdateHelperText(std::wstring(item.name) +
                (confirmed ? L" thu thập hoàn tất" : L" thu thập chưa xác nhận hoặc thất bại"));
        }
        if (!ManagedThread::SleepCancellable(500)) return 0;
    }
    
    // 采集完成，返回地图
    // 易语言封包: 445300003912120086030000
    // 地图ID: 86 03 00 00 → 小端序 0x00000386 = 902
    if (ManagedThread::StopRequested()) return 0;
    const bool returned = SendEnterScenePacket(902);
    if (!ManagedThread::SleepCancellable(500)) return 0;
    UIBridge::Instance().UpdateHelperText(allConfirmed && returned ? L"Thu thập nhanh hoàn tất!" :
        hasUnconfirmedEgg ? L"Thu thập nhanh kết thúc: Chưa xác nhận kết quả nhặt Trứng Tọa Kỵ, có thể còn mục chưa xong" :
        L"Thu thập nhanh kết thúc: Có mục thất bại hoặc chưa xác nhận");
    
    return 0;
}

/** 一键采集所有选中的材料 */
BOOL StartOneKeyCollectPacket(DWORD flags) {
    if (flags == 0) {
        UIBridge::Instance().UpdateHelperText(L"Vui lòng chọn nguyên liệu cần thu thập trước");
        return FALSE;
    }
    
    if (g_userId == 0) {
        UIBridge::Instance().UpdateHelperText(L"Vui lòng vào game trước");
        return FALSE;
    }
    
    if (g_collectAutoMode.exchange(true)) return FALSE;
    DWORD* pFlags = new DWORD(flags);
    if (ManagedThread::Start(L"collect", [pFlags]() { CollectThreadProc(pFlags); })) return TRUE;
    delete pFlags;
    g_collectAutoMode = false;
    UIBridge::Instance().UpdateHelperText(L"Khởi tạo luồng thu thập thất bại");
    return FALSE;
}

/** 处理采集响应（在HookedRecv中调用）
 * 
 * 根据AS3代码 StoneControl.as 和 MainModel.as：
 * - statusid 在封包的 Params 字段（mParams），不是 body
 * - statusid = 1: 开始采集（播放采集动画）
 * - statusid = 2: 采集完成，获得物品（body: stuffid, stuffcount, userid）
 * - statusid = 3: 采集全部结束（body: userid）
 * - statusid = 4: 额外获得物品（body: stuffid, stuffcount）
 * - statusid = -1: 每日采集次数用完
 * - statusid = -2: 未装备采集工具
 */
void ProcessCollectResponse(const GamePacket& packet) {
    // statusid 在封包的 Params 字段（AS3: event.msg.mParams）
    const int32_t statusid = static_cast<int32_t>(packet.params);
    g_collectStatus = statusid;

    // statusid = 2 单次采集完成，3 采集全部结束
    if (statusid == 2 || statusid == 3) {
        g_collectFinished = true;
    }
}
