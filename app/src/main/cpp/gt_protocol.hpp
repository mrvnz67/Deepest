#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "obf.hpp"

namespace di::multibot {

inline const std::string kGameVersion = OBF("5.63");
inline constexpr std::uint32_t kProtocol = 229;
inline constexpr std::int32_t kFHash = -716928004;

inline const std::string kDefaultRid = OBF("025B42980AFB659E0394C846233653FF");
inline const std::string kDefaultMac = OBF("74:d4:dd:6c:24:e1");
inline const std::string kDefaultWk = OBF("788E366E74D2D098398A35C3F6360DDA");
inline const std::string kDefaultHash = OBF("381621508");
inline const std::string kDefaultHash2 = OBF("-332772458");
inline const std::string kDefaultFz = OBF("18274296");
inline const std::string kDefaultZf = OBF("1597752569");
inline const std::string kDefaultPlatformId = OBF("15,1,0");
inline const std::string kDefaultCountry = OBF("us");

inline constexpr std::uint32_t kMsgServerHello = 1;
inline constexpr std::uint32_t kMsgText = 2;
inline constexpr std::uint32_t kMsgGameMessage = 3;
inline constexpr std::uint32_t kMsgGamePacket = 4;
inline constexpr std::uint32_t kMsgTrack = 6;
inline constexpr std::uint32_t kMsgClientLogRequest = 7;

inline constexpr std::size_t kGamePacketSize = 56;
inline constexpr std::uint32_t kFlagExtended = 0x00000008u;

enum class GamePacketType : std::uint8_t {
    State = 0x00,
    CallFunction = 0x01,
    UpdateStatus = 0x02,
    TileChangeRequest = 0x03,
    SendMapData = 0x04,
    SendTileUpdateData = 0x05,
    SendTileUpdateDataMultiple = 0x06,
    TileActivateRequest = 0x07,
    TileApplyDamage = 0x08,
    SendInventoryState = 0x09,
    ItemActivateRequest = 0x0A,
    ItemActivateObjectRequest = 0x0B,
    SendTileTreeState = 0x0C,
    ModifyItemInventory = 0x0D,
    ItemChangeObject = 0x0E,
    SendLock = 0x0F,
    SendItemDatabaseData = 0x10,
    SendParticleEffect = 0x11,
    SetIconState = 0x12,
    ItemEffect = 0x13,
    SetCharacterState = 0x14,
    PingReply = 0x15,
    PingRequest = 0x16,
    GotPunched = 0x17,
    AppCheckResponse = 0x18,
    AppIntegrityFail = 0x19,
    Disconnect = 0x1A,
    BattleJoin = 0x1B,
    BattleEvent = 0x1C,
    UseDoor = 0x1D,
    SendParental = 0x1E,
    GoneFishin = 0x1F,
    Steam = 0x20,
    PetBattle = 0x21,
    Npc = 0x22,
    Special = 0x23,
    SendParticleEffectV2 = 0x24,
    ActiveArrowToItem = 0x25,
    SelectTileIndex = 0x26,
    SendPlayerTributeData = 0x27,
    FtueSetItemToQuickInventory = 0x28,
    PveNpc = 0x29,
    PvpCardBattle = 0x2A,
    PveApplyPlayerDamage = 0x2B,
    PveNpcPositionUpdate = 0x2C,
    SetExtraMods = 0x2D,
    OnStepOnTileMod = 0x2E,
};

std::string Md5Upper(std::string_view s);
std::int32_t HashString(std::string_view s);
std::string ComputeKlv(std::string_view gameVersion, std::string_view protocol,
                       std::string_view rid, std::int32_t hashVal);
std::string RandomHex(std::size_t nibbles);
std::string RandomMac();
std::string RandomDigits(int count);
std::string Trim(std::string_view s);
std::string Lower(std::string s);

struct GameUpdatePacket {
    std::uint8_t packetType{};
    std::uint8_t objectType{};
    std::uint8_t jumpCount{};
    std::uint8_t animationType{};
    std::uint32_t netId{};
    std::int32_t targetNetId{};
    std::uint32_t flags{};
    float floatVariable{};
    std::uint32_t value{};
    float vectorX{};
    float vectorY{};
    float vectorX2{};
    float vectorY2{};
    float particleRotation{};
    std::int32_t intX{};
    std::int32_t intY{};
    std::vector<std::uint8_t> extraData;

    static std::optional<GameUpdatePacket> FromBytes(std::span<const std::uint8_t> data);
    std::vector<std::uint8_t> ToBytes() const;
};

struct Vec2f {
    float x{};
    float y{};
};

struct Variant {
    enum class Type { Unknown, Float, String, Vec2, Vec3, Unsigned, Signed };
    Type type = Type::Unknown;
    float f = 0.0f;
    std::string s;
    Vec2f v2{};
    float vz = 0.0f;
    std::uint32_t u = 0;
    std::int32_t i = 0;

    std::string AsString() const;
    std::int32_t AsInt32() const { return type == Type::Signed ? i : 0; }
    std::uint32_t AsUInt32() const { return type == Type::Unsigned ? u : 0; }
    Vec2f AsVec2() const { return type == Type::Vec2 ? v2 : Vec2f{}; }
};

struct VariantList {
    std::vector<Variant> variants;

    static std::optional<VariantList> Deserialize(std::span<const std::uint8_t> data);
    const Variant* Get(std::size_t index) const;
    std::string ArgString(std::size_t index) const;
    std::int32_t ArgInt(std::size_t index) const;
};

std::vector<std::uint8_t> MakeTextPacket(std::string_view text);
std::vector<std::uint8_t> MakeGameMessagePacket(std::string_view text);
std::vector<std::uint8_t> MakeGamePacket(const GameUpdatePacket& pkt);

struct IncomingPacket {
    enum class Type { ServerHello, Text, GameMessage, GameUpdate, Track, ClientLogRequest, Unknown };
    Type type = Type::Unknown;
    std::string text;
    GameUpdatePacket gameUpdate;
    std::uint32_t msgType = 0;
    std::vector<std::uint8_t> data;

    static std::optional<IncomingPacket> Parse(std::span<const std::uint8_t> data);
};

}  // namespace di::multibot
