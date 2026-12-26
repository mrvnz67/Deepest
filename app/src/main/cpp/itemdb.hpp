#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace di {
struct ItemInfoFull {
    uint32_t Id = 0;
    uint16_t Flags = 0;
    uint8_t Type = 0;
    uint8_t Material = 0;
    std::string Name;
    std::string Texture;
    uint32_t TextureHash = 0;
    uint8_t VisualEffect = 0;
    uint32_t CookingTime = 0;
    uint8_t CoordX = 0;
    uint8_t CoordY = 0;
    uint8_t TextureType = 0;
    uint8_t Stripey = 0;
    uint8_t CollisionType = 0;
    uint8_t Health = 0;
    uint32_t ResetTime = 0;
    uint8_t ClothingType = 0;
    uint16_t Rarity = 0;
    uint8_t MaxAmount = 0;
    std::string ExtraFile;
    uint32_t ExtraFileHash = 0;
    uint32_t AnimationTime = 0;
    uint32_t GrowTime = 0;
    uint32_t Ingredient = 0;
    uint32_t FxFlag = 0;
    uint8_t SeedBg = 0;
    uint8_t SeedFg = 0;
    uint32_t SeedColor = 0;
    uint32_t SeedOverlayColor = 0;
};
bool ItemDbLoad(const char* path);
bool ItemDbEnsure(const char* dir);
bool ItemDbReady();
bool ItemDbName(uint32_t id, std::string* out);
bool ItemDbType(uint32_t id, uint8_t* out);
bool ItemDbId(const std::string& name, uint32_t* out);
bool ItemDbInfo(uint32_t id, ItemInfoFull* out);
std::vector<std::pair<uint32_t, std::string>> ItemDbSearch(const std::string& sub, int max);
std::vector<ItemInfoFull> ItemDbSearchFull(const std::string& sub, int max);
int ItemDbCount();
const char* ItemDbTypeName(uint8_t t);
const char* ItemDbClothingName(uint8_t c);
const char* ItemDbCollisionName(uint8_t c);
const char* ItemDbMaterialName(uint8_t m);
const char* ItemDbTextureTypeName(uint8_t t);
}  // namespace di

bool IsSolidItemId(int id);
