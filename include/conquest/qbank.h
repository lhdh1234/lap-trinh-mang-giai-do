#ifndef CONQUEST_QBANK_H
#define CONQUEST_QBANK_H
/* Ngân hàng câu đố vui (Phase 4). Dữ liệu nằm trong file văn bản UTF-8, KHÔNG nằm trong mã C:
 *   id|category|difficulty|question|A|B|C|D|answer|explanation      (dòng bắt đầu bằng # là chú thích)
 * Server giữ đáp án; client chỉ nhận id, câu hỏi và 4 phương án (xem game_proto.h). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "conquest/game_config.h"

typedef enum { QB_EASY = 0, QB_MEDIUM = 1, QB_HARD = 2 } QbDiff;
typedef struct {
    uint16_t id;
    QbDiff diff;
    uint8_t correct;                 /* 0..3 = A..D */
    char category[24], text[256], opt[4][128], explanation[256];
} Question;
typedef struct { Question q[QB_N_TOTAL]; int n; } QBank;

/* Nạp và kiểm tra cấu trúc (đủ 10 trường, UTF-8 hợp lệ, id duy nhất, 4 phương án khác nhau, đáp án A-D).
 * 0 = ổn, -1 = lỗi (err mô tả dòng lỗi). */
int qbank_load(QBank *b, const char *path, char *err, size_t errcap);
/* Kiểm tra đúng QB_N_EASY / QB_N_MEDIUM / QB_N_HARD câu. */
int qbank_check_counts(const QBank *b, char *err, size_t errcap);
const Question *qbank_find(const QBank *b, uint16_t id);
bool qbank_valid_utf8(const char *s);
#endif
