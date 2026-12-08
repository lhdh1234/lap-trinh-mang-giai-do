#ifndef CONQUEST_GAME_CONFIG_H
#define CONQUEST_GAME_CONFIG_H
/* Nguồn cấu hình duy nhất cho Game Engine (Phase 4). Server, test và tài liệu đọc từ đây.
 *
 * LUẬT ĐÃ XÁC NHẬN (REQUIREMENTS.md): thời lượng 4 giờ, chu kỳ 30 giây, sản lượng 30 gỗ / 15 đá / 5 sắt.
 * CHÍNH SÁCH DEMO TẠM THỜI (chưa xác nhận, xem REQUIREMENTS.md "Quyết định tạm thời Phase 4"):
 *   - tài nguyên ban đầu = 0; quyền khai thác không bị mất; nhiều đội cùng khai thác một mỏ được;
 *   - tick chung của cả trận (k × 30 s kể từ lúc bắt đầu), quyền cấp sau tick nào thì trả từ tick kế;
 *   - di chuyển theo ô lưới, mỗi bước 1 ô (4 hướng) trong vùng bản đồ.  */

/* ---- Luật đã xác nhận ---- */
#define GE_MATCH_MS        (4LL * 60 * 60 * 1000)   /* 4 giờ */
#define GE_TICK_MS         30000LL                  /* chu kỳ phát tài nguyên */
#define GE_YIELD_WOOD      30u
#define GE_YIELD_STONE     15u
#define GE_YIELD_IRON      5u

#define GE_YIELD_GOLD      5u                       /* vàng mỗi lâu đài đang chiếm, mỗi chu kỳ */

/* ---- Phase 5: chính sách demo (chưa xác nhận, REQUIREMENTS.md "Quyết định tạm thời Phase 5") ---- */
#define GE_CASTLE_START_DEF 0u                      /* lâu đài ban đầu trung lập, DEF 0 */
#define GE_SHOP_MAX_QTY    99u                      /* số lượng tối đa mỗi lần mua */
#define GE_INV_MAX         9999u                    /* tối đa mỗi loại vật phẩm trong kho của đội */
#define GE_SHOP_AT_CASTLE  1                        /* 1: chỉ mua khi đứng ở một lâu đài (cửa hàng theo ngữ cảnh lâu đài) */
#define GE_WEAPON_SPENT_ON_FAIL 1                   /* 1: tấn công hợp lệ nhưng ATK < DEF vẫn tiêu thụ vũ khí */

/* ---- Phase 6: chat đội (chính sách demo, REQUIREMENTS.md "Quyết định tạm thời Phase 6") ---- */
#define GE_CHAT_MAX_BYTES  200                      /* độ dài tối đa của một tin (UTF-8, tính theo byte) */
#define GE_CHAT_BURST      5                        /* tối đa 5 tin ... */
#define GE_CHAT_WINDOW_MS  10000LL                  /* ... trong mỗi 10 giây (chống spam) */
#define GE_CHAT_HISTORY    30                       /* số tin giữ ở client (lịch sử có giới hạn, không lưu đĩa) */
#define GE_RESYNC_MIN_MS   1000LL                   /* khoảng cách tối thiểu giữa hai yêu cầu đồng bộ lại của một client */

/* ---- Chính sách demo (Phase 4) ---- */
#define GE_START_WOOD      0u
#define GE_START_STONE     0u
#define GE_START_IRON      0u
#define GE_START_GOLD      0u
#define GE_RES_MAX         999999999u               /* tài nguyên bão hòa ở đây, không tràn số */
#define GE_MAX_RIGHTS_PER_TEAM 18                   /* 6 mỏ × 3 loại = không giới hạn thực tế; hạ xuống để thử luật khác */
#define GE_MOVE_COOLDOWN_MS 25LL                    /* chống chạy nhanh bằng cách gửi hàng loạt MOVE */
#define GE_INTERACT_RADIUS 4                        /* vùng tương tác quanh mỏ/lâu đài: khoảng cách Chebyshev (ô lưới) tối đa; MỘT nơi cấu hình cho server và client */
#define GE_TIME_SYNC_MS    5000LL                   /* chu kỳ gửi MATCH_TIME_SYNC */
#define GE_QBANK_PATH      "assets/questions/questions.vi.txt"

/* Bản đồ logic (đơn vị ô lưới, khớp bản đồ Phase 1; toạ độ render suy ra từ đây ở phía UI). */
#define GM_X_MIN 2
#define GM_X_MAX 62
#define GM_Y_MIN 3
#define GM_Y_MAX 29
#define GM_MINES   6
#define GM_CASTLES 3
#define GM_SITES   (GM_MINES + GM_CASTLES)
#define GE_MINE_RES 3                               /* gỗ, đá, sắt */

/* Ngân hàng câu hỏi: đúng 100 câu. */
#define QB_N_EASY   40
#define QB_N_MEDIUM 40
#define QB_N_HARD   20
#define QB_N_TOTAL  (QB_N_EASY + QB_N_MEDIUM + QB_N_HARD)
#endif
