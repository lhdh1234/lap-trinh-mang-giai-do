#include "conquest/qbank.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool qbank_valid_utf8(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n = *p < 0x80 ? 0 : (*p >> 5) == 6 ? 1 : (*p >> 4) == 14 ? 2 : (*p >> 3) == 30 ? 3 : -1;
        if (n < 0) return false;
        p++;
        while (n--) { if ((*p & 0xC0) != 0x80) return false; p++; }
    }
    return true;
}

static int fail(char *err, size_t cap, int line, const char *msg) {
    if (err && cap) snprintf(err, cap, "dòng %d: %s", line, msg);
    return -1;
}

static bool copy_field(char *dst, size_t cap, const char *s, size_t len) {
    if (len == 0 || len >= cap) return false;
    memcpy(dst, s, len);
    dst[len] = 0;
    return qbank_valid_utf8(dst);
}

int qbank_load(QBank *b, const char *path, char *err, size_t errcap) {
    memset(b, 0, sizeof(*b));
    FILE *f = fopen(path, "rb");
    if (!f) { if (err) snprintf(err, errcap, "không mở được %s", path); return -1; }
    char line[2048];
    int ln = 0;
    while (fgets(line, sizeof(line), f)) {
        ln++;
        size_t n = strlen(line);
        if (n == sizeof(line) - 1 && line[n - 1] != '\n') { fclose(f); return fail(err, errcap, ln, "dòng quá dài"); }
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (n == 0 || line[0] == '#') continue;
        if (b->n >= QB_N_TOTAL) { fclose(f); return fail(err, errcap, ln, "quá nhiều câu hỏi"); }
        const char *fld[10];
        size_t len[10];
        int k = 0;
        const char *s = line;
        for (;;) {
            const char *bar = strchr(s, '|');
            if (k >= 10) { fclose(f); return fail(err, errcap, ln, "thừa trường"); }
            fld[k] = s;
            len[k] = bar ? (size_t)(bar - s) : strlen(s);
            k++;
            if (!bar) break;
            s = bar + 1;
        }
        if (k != 10) { fclose(f); return fail(err, errcap, ln, "cần đúng 10 trường"); }
        Question *q = &b->q[b->n];
        char num[16];
        if (len[0] == 0 || len[0] >= sizeof(num)) { fclose(f); return fail(err, errcap, ln, "id không hợp lệ"); }
        memcpy(num, fld[0], len[0]); num[len[0]] = 0;
        char *end;
        long id = strtol(num, &end, 10);
        if (*end || id < 1 || id > 65535) { fclose(f); return fail(err, errcap, ln, "id không hợp lệ"); }
        q->id = (uint16_t)id;
        for (int i = 0; i < b->n; i++) if (b->q[i].id == q->id) { fclose(f); return fail(err, errcap, ln, "id trùng"); }
        if (!copy_field(q->category, sizeof(q->category), fld[1], len[1])) { fclose(f); return fail(err, errcap, ln, "category sai"); }
        if (len[2] == 4 && !strncmp(fld[2], "easy", 4)) q->diff = QB_EASY;
        else if (len[2] == 6 && !strncmp(fld[2], "medium", 6)) q->diff = QB_MEDIUM;
        else if (len[2] == 4 && !strncmp(fld[2], "hard", 4)) q->diff = QB_HARD;
        else { fclose(f); return fail(err, errcap, ln, "difficulty phải là easy/medium/hard"); }
        if (!copy_field(q->text, sizeof(q->text), fld[3], len[3])) { fclose(f); return fail(err, errcap, ln, "câu hỏi rỗng/quá dài/UTF-8 sai"); }
        for (int o = 0; o < 4; o++)
            if (!copy_field(q->opt[o], sizeof(q->opt[o]), fld[4 + o], len[4 + o])) { fclose(f); return fail(err, errcap, ln, "phương án rỗng/quá dài/UTF-8 sai"); }
        for (int a = 0; a < 4; a++) for (int c = a + 1; c < 4; c++)
            if (!strcmp(q->opt[a], q->opt[c])) { fclose(f); return fail(err, errcap, ln, "hai phương án trùng nhau"); }
        if (len[8] != 1 || fld[8][0] < 'A' || fld[8][0] > 'D') { fclose(f); return fail(err, errcap, ln, "answer phải là A-D"); }
        q->correct = (uint8_t)(fld[8][0] - 'A');
        if (!copy_field(q->explanation, sizeof(q->explanation), fld[9], len[9])) { fclose(f); return fail(err, errcap, ln, "explanation sai"); }
        for (int i = 0; i < b->n; i++) if (!strcmp(b->q[i].text, q->text)) { fclose(f); return fail(err, errcap, ln, "câu hỏi trùng nội dung"); }
        b->n++;
    }
    fclose(f);
    return 0;
}

int qbank_check_counts(const QBank *b, char *err, size_t errcap) {
    int c[3] = { 0, 0, 0 };
    for (int i = 0; i < b->n; i++) c[b->q[i].diff]++;
    if (b->n != QB_N_TOTAL || c[QB_EASY] != QB_N_EASY || c[QB_MEDIUM] != QB_N_MEDIUM || c[QB_HARD] != QB_N_HARD) {
        if (err) snprintf(err, errcap, "cần %d/%d/%d câu dễ/trung bình/khó, có %d/%d/%d", QB_N_EASY, QB_N_MEDIUM, QB_N_HARD, c[0], c[1], c[2]);
        return -1;
    }
    return 0;
}

const Question *qbank_find(const QBank *b, uint16_t id) {
    for (int i = 0; i < b->n; i++) if (b->q[i].id == id) return &b->q[i];
    return NULL;
}
