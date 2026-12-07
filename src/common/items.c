#include "conquest/items.h"

const ItemDef item_catalog[IT_COUNT] = {
    { IT_FENCE,       IT_DEFENSE, "Fence",       200,  {  200,   50,    0 } },
    { IT_WOOD_WALL,   IT_DEFENSE, "Wood Wall",   1000, { 1000,  100,  100 } },
    { IT_STONE_WALL,  IT_DEFENSE, "Stone Wall",  3000, {  200, 1000,  200 } },
    { IT_LEGEND_WALL, IT_DEFENSE, "Legend Wall", 8000, { 1000, 2000, 1000 } },
    { IT_BALLISTA,    IT_WEAPON,  "Ballista",    1000, { 1500,    0,  200 } },
    { IT_CATAPULT,    IT_WEAPON,  "Catapult",    3000, {  400, 1500,  300 } },
    { IT_CANNON,      IT_WEAPON,  "Cannon",      8000, {  500, 2500, 1800 } },
};
const ItemDef *item_find(int id) { return id >= 0 && id < IT_COUNT ? &item_catalog[id] : 0; }
