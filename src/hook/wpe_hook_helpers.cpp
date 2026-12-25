#include "activity_actions.h"
#include "packet_hijack.h"
#include "packet_io.h"
#include "utils.h"

#include <cctype>
#include <cstdlib>

namespace {

struct ItemNameEntry {
    uint32_t id;
    const wchar_t* name;
};

struct ItemPriceEntry {
    uint32_t id;
    uint32_t price;
};

struct PacketLabelEntry {
    uint32_t opcode;
    const char* label;
};

constexpr char HEX_DIGITS[] = "0123456789abcdef";

bool TryParseHexBytePair(char high, char low, BYTE& value) {
    auto hexValue = [](unsigned char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };

    int hi = hexValue(static_cast<unsigned char>(high));
    int lo = hexValue(static_cast<unsigned char>(low));
    if (hi < 0 || lo < 0) {
        return false;
    }

    value = static_cast<BYTE>((hi << 4) | lo);
    return true;
}

static const PacketLabelEntry g_packetLabelEntries[] = {
    {1186049, "Chuẩn bị chiến đấu"},
    {1317120, "Bắt đầu chiến đấu"},
    {1317121, "Bắt đầu lượt đấu"},
    {1317122, "Tổng kết lượt đấu"},
    {1317123, "Xóa Buff chiến đấu"},
    {1317124, "Buff chiến đấu"},
    {1317126, "Lượt đổi Yêu quái"},
    {1317127, "Kinh nghiệm chiến đấu"},
    {1317130, "Kinh nghiệm mới chiến đấu"},
    {1317131, "Danh sách Buff chiến đấu"},
    {1317154, "Kỹ năng chiến đấu"},
    {1317216, "Yêu quái tăng cấp"},
    {1317256, "Phần thưởng chiến đấu"},
    {1186056, "Yêu cầu kết thúc trận"},
    {1186232, "Xem trận tổ đội"},
    {1186233, "Xem chuẩn bị chiến đấu"},
    {1186113, "Thoát đại chiến"},
    {1316469, "Chiến đấu người chơi"},
    {1184313, "Vào bản đồ"},
    {1315395, "Phản hồi vào bản đồ"},
    {1184519, "Đổi kênh"},
    {1315591, "Phản hồi đổi kênh"},
    {1184317, "DS người chơi bản đồ"},
    {1315086, "Phản hồi DS người chơi bản đồ"},
    {1315075, "Thêm người chơi vào bản đồ"},
    {1315328, "Xóa người chơi khỏi bản đồ"},
    {1315124, "Thay thế người chơi"},
    {1183750, "Vào thế giới"},
    {1314822, "Phản hồi vào thế giới"},
    {1184029, "Rời thế giới"},
    {1315101, "Phản hồi rời thế giới"},
    {1186818, "Hồi máu Bối Bối"},
    {1185809, "Tra cứu Linh Ngọc"},
    {1316881, "Danh sách Linh Ngọc"},
    {1185814, "Phân giải Linh Ngọc"},
    {1316886, "Phản hồi phân giải"},
    {1185819, "Phân giải hàng loạt"},
    {1316891, "Phản hồi phân giải hàng loạt"},
    {1318401, "Túi Yêu quái"},
    {1315083, "Tin nhắn trò chuyện"},
    {1316376, "Trò chuyện gia tộc"},
};

}  // namespace

std::wstring GetItemName(uint32_t itemId) {
    static const ItemNameEntry itemNames[] = {
        {100005, L"Bàn Đào"},
        {100006, L"Đại Kim Sang Dược"},
        {100009, L"Thiên Tiên Ngọc Lộ"},
        {100010, L"Thuốc Pháp Lực Nhỏ"},
        {100011, L"Thuốc Pháp Lực Vừa"},
        {100012, L"Thuốc Pháp Lực Lớn"},
        {100031, L"Hoạt Huyết Tán"},
        {100034, L"Thiên Hương Hoàn"},
        {100758, L"Bồi Nguyên Kim Đan"},
    };

    for (const auto& entry : itemNames) {
        if (entry.id == itemId) {
            return entry.name;
        }
    }

    return std::to_wstring(itemId);
}

std::string HexToString(const BYTE* pData, DWORD dwSize, bool spaced) {
    if (dwSize == 0) {
        return "";
    }

    std::string result;
    result.reserve(static_cast<size_t>(dwSize) * (spaced ? 3 : 2) - (spaced ? 1 : 0));
    for (DWORD i = 0; i < dwSize; i++) {
        BYTE value = pData[i];
        result.push_back(HEX_DIGITS[(value >> 4) & 0x0F]);
        result.push_back(HEX_DIGITS[value & 0x0F]);
        if (spaced && i < dwSize - 1) {
            result.push_back(' ');
        }
    }
    return result;
}

std::vector<BYTE> StringToHex(const std::string& str) {
    std::vector<BYTE> result;
    std::string cleanStr;
    cleanStr.reserve(str.size());

    for (char c : str) {
        if (std::isxdigit(static_cast<unsigned char>(c))) {
            cleanStr.push_back(c);
        }
    }

    if (cleanStr.length() % 2 != 0) {
        cleanStr.insert(cleanStr.begin(), '0');
    }

    result.reserve(cleanStr.length() / 2);
    for (size_t i = 0; i + 1 < cleanStr.length(); i += 2) {
        BYTE value = 0;
        if (!TryParseHexBytePair(cleanStr[i], cleanStr[i + 1], value)) {
            result.clear();
            return result;
        }
        result.push_back(value);
    }

    return result;
}

BOOL ExtractLoginKeyFromPacket(const BYTE* pData, DWORD len) {
    if (len < 12) return FALSE;

    std::string hexPacket = HexToString(pData, len, false);
    for (auto& c : hexPacket) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }

    SetLoginKey(Utf8ToWide(hexPacket));
    return TRUE;
}

std::wstring BuildLoginUrl(const std::wstring& hexPacket) {
    // 去掉空白符，兼容从 WPE 直接复制带空格的十六进制串；拒绝非 ASCII 字符，
    // 避免 wchar_t 截断成 char 时误判为合法十六进制。
    std::string cleanedHex;
    cleanedHex.reserve(hexPacket.size());
    for (const wchar_t ch : hexPacket) {
        if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n') {
            continue;
        }
        if (ch > 0x7F) {
            return L"";
        }
        cleanedHex.push_back(static_cast<char>(ch));
    }

    constexpr size_t kPrefixLen = 28;
    if (cleanedHex.length() <= kPrefixLen) {
        return L"";
    }

    const size_t payloadLen = cleanedHex.length() - kPrefixLen;
    if ((payloadLen & 1U) != 0) {
        return L"";
    }

    std::string keyText;
    keyText.reserve(payloadLen / 2);
    for (size_t i = kPrefixLen; i + 1 < cleanedHex.length(); i += 2) {
        BYTE b = 0;
        if (!TryParseHexBytePair(cleanedHex[i], cleanedHex[i + 1], b)) {
            return L"";
        }
        keyText.push_back(static_cast<char>(b));
    }
    if (keyText.empty()) {
        return L"";
    }

    return L"http://enter.wanwan4399.com/bin-debug/KBgameindex.html?" + Utf8ToWide(keyText);
}

std::string GetPacketLabel(uint32_t opcode, bool bSend) {
    (void)bSend;
    for (const auto& entry : g_packetLabelEntries) {
        if (entry.opcode == opcode) {
            return entry.label;
        }
    }
    return "";
}
