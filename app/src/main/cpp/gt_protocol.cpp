#include "gt_protocol.hpp"

#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <random>
#include <stdexcept>

namespace di::multibot {

namespace {

void PutU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

void PutU32At(std::vector<std::uint8_t>& out, std::size_t off, std::uint32_t v) {
    out[off] = static_cast<std::uint8_t>(v & 0xFF);
    out[off + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    out[off + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    out[off + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

void PutF32At(std::vector<std::uint8_t>& out, std::size_t off, float f) {
    std::uint32_t v = 0;
    std::memcpy(&v, &f, sizeof(v));
    PutU32At(out, off, v);
}

std::uint32_t ReadU32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> d) : data_(d) {}

    bool Need(std::size_t n) const { return pos_ + n <= data_.size(); }
    std::size_t Remaining() const { return data_.size() - pos_; }

    std::uint8_t U8() {
        if (!Need(1)) throw std::runtime_error("short read");
        return data_[pos_++];
    }
    std::uint32_t U32() {
        if (!Need(4)) throw std::runtime_error("short read");
        std::uint32_t v = ReadU32(data_.data() + pos_);
        pos_ += 4;
        return v;
    }
    std::int32_t I32() { return static_cast<std::int32_t>(U32()); }
    float F32() {
        std::uint32_t v = U32();
        float f = 0.0f;
        std::memcpy(&f, &v, sizeof(f));
        return f;
    }
    std::string Bytes(std::size_t n) {
        if (!Need(n)) throw std::runtime_error("short read");
        std::string s(reinterpret_cast<const char*>(data_.data() + pos_), n);
        pos_ += n;
        return s;
    }

private:
    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
};

std::string ReadTerminated(std::span<const std::uint8_t> payload) {
    std::size_t n = 0;
    while (n < payload.size() && payload[n] != 0) ++n;
    return std::string(reinterpret_cast<const char*>(payload.data()), n);
}

std::string FloatToString(float f) {
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), f);
    if (res.ec != std::errc()) return "0";
    return std::string(buf, res.ptr);
}

// Compact RFC 1321 MD5.
struct Md5 {
    std::uint32_t a = 0x67452301u, b = 0xefcdab89u, c = 0x98badcfeu, d = 0x10325476u;
    std::uint64_t bits = 0;
    std::uint8_t buf[64]{};
    std::size_t used = 0;

    static std::uint32_t Rotl(std::uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }

    void Block(const std::uint8_t* p) {
        static constexpr std::uint32_t K[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static constexpr int S[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                      5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                      4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                      6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        std::uint32_t M[16];
        for (int i = 0; i < 16; ++i) M[i] = ReadU32(p + i * 4);
        std::uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            std::uint32_t F = 0;
            int g = 0;
            if (i < 16) {
                F = (B & C) | (~B & D);
                g = i;
            } else if (i < 32) {
                F = (D & B) | (~D & C);
                g = (5 * i + 1) % 16;
            } else if (i < 48) {
                F = B ^ C ^ D;
                g = (3 * i + 5) % 16;
            } else {
                F = C ^ (B | ~D);
                g = (7 * i) % 16;
            }
            std::uint32_t tmp = D;
            D = C;
            C = B;
            B = B + Rotl(A + F + K[i] + M[g], S[i]);
            A = tmp;
        }
        a += A;
        b += B;
        c += C;
        d += D;
    }

    void Update(const std::uint8_t* p, std::size_t n) {
        bits += static_cast<std::uint64_t>(n) * 8;
        while (n > 0) {
            std::size_t take = 64 - used;
            if (take > n) take = n;
            std::memcpy(buf + used, p, take);
            used += take;
            p += take;
            n -= take;
            if (used == 64) {
                Block(buf);
                used = 0;
            }
        }
    }

    std::array<std::uint8_t, 16> Final() {
        std::uint64_t bitCount = bits;
        std::uint8_t pad = 0x80;
        Update(&pad, 1);
        std::uint8_t zero = 0;
        while (used != 56) Update(&zero, 1);
        std::uint8_t len[8];
        for (int i = 0; i < 8; ++i) len[i] = static_cast<std::uint8_t>((bitCount >> (8 * i)) & 0xFF);
        Update(len, 8);
        std::array<std::uint8_t, 16> out{};
        std::uint32_t st[4] = {a, b, c, d};
        for (int i = 0; i < 4; ++i) {
            std::uint32_t v = st[i];
            out[i * 4] = static_cast<std::uint8_t>(v & 0xFF);
            out[i * 4 + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
            out[i * 4 + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
            out[i * 4 + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
        }
        return out;
    }
};

std::mt19937& Rng() {
    static thread_local std::mt19937 gen(std::random_device{}());
    return gen;
}

}  // namespace

std::string Md5Upper(std::string_view s) {
    Md5 ctx;
    ctx.Update(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
    auto d = ctx.Final();
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.resize(32);
    for (int i = 0; i < 16; ++i) {
        out[i * 2] = kHex[(d[i] >> 4) & 0xF];
        out[i * 2 + 1] = kHex[d[i] & 0xF];
    }
    return out;
}

std::int32_t HashString(std::string_view s) {
    std::uint32_t h = 0x55555555u;
    for (unsigned char c : s) h = (h << 5) | (h >> 27), h += c;
    h = (h << 5) | (h >> 27);
    return static_cast<std::int32_t>(h);
}

std::string ComputeKlv(std::string_view gameVersion, std::string_view protocol, std::string_view rid,
                       std::int32_t hashVal) {
    static constexpr std::string_view k1 = "832aac071ffbcfc15bfe1d0a7ad15221";
    static constexpr std::string_view k2 = "709296ddd04fc4074a7b443ecc0799aa";
    static constexpr std::string_view k3 = "623de1e8fff22a2b3e0d7e01593e7c22";
    static constexpr std::string_view k4 = "bb835e5a57e6c88e2449499ca487ced2";
    static constexpr std::string_view k5 = "ea76e4d6009282186063fe9465f2d9ab";
    std::string combined;
    combined += Md5Upper(Md5Upper(gameVersion));
    combined += k1;
    combined += Md5Upper(Md5Upper(Md5Upper(protocol)));
    combined += k2;
    combined += k3;
    combined += Md5Upper(Md5Upper(rid));
    combined += k4;
    combined += Md5Upper(Md5Upper(std::to_string(hashVal)));
    combined += k5;
    return Md5Upper(combined);
}

std::string RandomHex(std::size_t nibbles) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out(nibbles, '0');
    for (auto& c : out) c = kHex[dist(Rng())];
    return out;
}

std::string RandomMac() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::uniform_int_distribution<int> dist(0, 15);
    std::string out = "02:00:00:00:00:00";
    for (int i = 0; i < 6; ++i) {
        out[i * 3] = kHex[dist(Rng())];
        out[i * 3 + 1] = kHex[dist(Rng())];
    }
    return out;
}

std::string RandomDigits(int count) {
    std::uniform_int_distribution<int> dist(0, 9);
    std::string out(count, '0');
    for (auto& c : out) c = static_cast<char>('0' + dist(Rng()));
    return out;
}

std::string Trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    auto ws = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (a < b && ws(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && ws(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

std::string Lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::optional<GameUpdatePacket> GameUpdatePacket::FromBytes(std::span<const std::uint8_t> data) {
    if (data.size() < kGamePacketSize) return std::nullopt;
    GameUpdatePacket p;
    p.packetType = data[0];
    p.objectType = data[1];
    p.jumpCount = data[2];
    p.animationType = data[3];
    p.netId = ReadU32(data.data() + 4);
    p.targetNetId = static_cast<std::int32_t>(ReadU32(data.data() + 8));
    p.flags = ReadU32(data.data() + 12);
    std::memcpy(&p.floatVariable, data.data() + 16, 4);
    p.value = ReadU32(data.data() + 20);
    std::memcpy(&p.vectorX, data.data() + 24, 4);
    std::memcpy(&p.vectorY, data.data() + 28, 4);
    std::memcpy(&p.vectorX2, data.data() + 32, 4);
    std::memcpy(&p.vectorY2, data.data() + 36, 4);
    std::memcpy(&p.particleRotation, data.data() + 40, 4);
    p.intX = static_cast<std::int32_t>(ReadU32(data.data() + 44));
    p.intY = static_cast<std::int32_t>(ReadU32(data.data() + 48));
    std::uint32_t extraSize = ReadU32(data.data() + 52);
    if (p.flags & kFlagExtended) {
        if (data.size() < kGamePacketSize + extraSize) return std::nullopt;
        p.extraData.assign(data.begin() + kGamePacketSize, data.begin() + kGamePacketSize + extraSize);
    }
    return p;
}

std::vector<std::uint8_t> GameUpdatePacket::ToBytes() const {
    std::uint32_t extraSize = (flags & kFlagExtended) ? static_cast<std::uint32_t>(extraData.size()) : 0u;
    std::vector<std::uint8_t> out(kGamePacketSize + extraSize, 0);
    out[0] = packetType;
    out[1] = objectType;
    out[2] = jumpCount;
    out[3] = animationType;
    PutU32At(out, 4, netId);
    PutU32At(out, 8, static_cast<std::uint32_t>(targetNetId));
    PutU32At(out, 12, flags);
    PutF32At(out, 16, floatVariable);
    PutU32At(out, 20, value);
    PutF32At(out, 24, vectorX);
    PutF32At(out, 28, vectorY);
    PutF32At(out, 32, vectorX2);
    PutF32At(out, 36, vectorY2);
    PutF32At(out, 40, particleRotation);
    PutU32At(out, 44, static_cast<std::uint32_t>(intX));
    PutU32At(out, 48, static_cast<std::uint32_t>(intY));
    PutU32At(out, 52, extraSize);
    if (extraSize > 0) std::memcpy(out.data() + kGamePacketSize, extraData.data(), extraSize);
    return out;
}

std::string Variant::AsString() const {
    switch (type) {
        case Type::Float: return FloatToString(f);
        case Type::String: return s;
        case Type::Vec2: return FloatToString(v2.x) + ", " + FloatToString(v2.y);
        case Type::Vec3: return FloatToString(v2.x) + ", " + FloatToString(v2.y) + ", " + FloatToString(vz);
        case Type::Unsigned: return std::to_string(u);
        case Type::Signed: return std::to_string(i);
        default: return "";
    }
}

std::optional<VariantList> VariantList::Deserialize(std::span<const std::uint8_t> data) {
    try {
        Reader r(data);
        VariantList list;
        std::size_t count = r.U8();
        list.variants.reserve(count);
        for (std::size_t n = 0; n < count; ++n) {
            r.U8();
            std::uint8_t rawType = r.U8();
            Variant v;
            switch (rawType) {
                case 1:
                    v.type = Variant::Type::Float;
                    v.f = r.F32();
                    break;
                case 2:
                    v.type = Variant::Type::String;
                    v.s = r.Bytes(r.U32());
                    break;
                case 3:
                    v.type = Variant::Type::Vec2;
                    v.v2.x = r.F32();
                    v.v2.y = r.F32();
                    break;
                case 4:
                    v.type = Variant::Type::Vec3;
                    v.v2.x = r.F32();
                    v.v2.y = r.F32();
                    v.vz = r.F32();
                    break;
                case 5:
                    v.type = Variant::Type::Unsigned;
                    v.u = r.U32();
                    break;
                case 9:
                    v.type = Variant::Type::Signed;
                    v.i = r.I32();
                    break;
                default:
                    v.type = Variant::Type::Unknown;
                    break;
            }
            list.variants.push_back(std::move(v));
        }
        return list;
    } catch (...) {
        return std::nullopt;
    }
}

const Variant* VariantList::Get(std::size_t index) const {
    if (index >= variants.size()) return nullptr;
    return &variants[index];
}

std::string VariantList::ArgString(std::size_t index) const {
    const Variant* v = Get(index);
    return v ? v->AsString() : std::string();
}

std::int32_t VariantList::ArgInt(std::size_t index) const {
    const Variant* v = Get(index);
    return v ? v->AsInt32() : 0;
}

std::vector<std::uint8_t> MakeTextPacket(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(4 + text.size() + 1);
    PutU32(out, kMsgText);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
    return out;
}

std::vector<std::uint8_t> MakeGameMessagePacket(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(4 + text.size() + 1);
    PutU32(out, kMsgGameMessage);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0);
    return out;
}

std::vector<std::uint8_t> MakeGamePacket(const GameUpdatePacket& pkt) {
    auto body = pkt.ToBytes();
    std::vector<std::uint8_t> out;
    out.reserve(4 + body.size());
    PutU32(out, kMsgGamePacket);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::optional<IncomingPacket> IncomingPacket::Parse(std::span<const std::uint8_t> data) {
    if (data.size() < 4) return std::nullopt;
    std::uint32_t msgType = ReadU32(data.data());
    auto payload = data.subspan(4);
    IncomingPacket out;
    switch (msgType) {
        case kMsgServerHello:
            out.type = Type::ServerHello;
            return out;
        case kMsgText:
            out.type = Type::Text;
            out.text = ReadTerminated(payload);
            return out;
        case kMsgGameMessage:
            out.type = Type::GameMessage;
            out.text = ReadTerminated(payload);
            return out;
        case kMsgGamePacket: {
            auto gp = GameUpdatePacket::FromBytes(payload);
            if (!gp) return std::nullopt;
            out.type = Type::GameUpdate;
            out.gameUpdate = std::move(*gp);
            return out;
        }
        case kMsgTrack:
            out.type = Type::Track;
            out.text = ReadTerminated(payload);
            return out;
        case kMsgClientLogRequest:
            out.type = Type::ClientLogRequest;
            return out;
        default:
            out.type = Type::Unknown;
            out.msgType = msgType;
            out.data.assign(payload.begin(), payload.end());
            return out;
    }
}

}  // namespace di::multibot
