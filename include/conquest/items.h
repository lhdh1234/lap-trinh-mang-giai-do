#ifndef CONQUEST_ITEMS_H
#define CONQUEST_ITEMS_H
/* Item Catalog (Phase 5): NGUỒN DỮ LIỆU DUY NHẤT cho 4 công trình phòng thủ và 3 vũ khí (REQUIREMENTS.md "Thông số vật phẩm").
 * Server dùng bảng này để tính giá/ATK/DEF; client nhận bảng từ server qua ITEM_CATALOG và không có bản sao riêng. */
#include <stdint.h>

#define IT_COUNT 7
typedef enum { IT_DEFENSE = 0, IT_WEAPON = 1 } ItemKind;
enum { IT_FENCE = 0, IT_WOOD_WALL, IT_STONE_WALL, IT_LEGEND_WALL, IT_BALLISTA, IT_CATAPULT, IT_CANNON };
typedef struct {
    uint8_t id, kind;
    const char *name;
    uint32_t power;                 /* DEF của công trình hoặc ATK của vũ khí */
    uint32_t cost[3];               /* gỗ, đá, sắt */
} ItemDef;
extern const ItemDef item_catalog[IT_COUNT];
const ItemDef *item_find(int id);   /* NULL nếu id không tồn tại */
#endif
