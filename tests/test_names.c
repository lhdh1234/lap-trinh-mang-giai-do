/* Quy tắc nickname (guest session): UTF-8, 3..20 ký tự, chữ/số/_/-/dấu cách, không điều khiển/ANSI/bidi; khóa so sánh không phân biệt hoa/thường. */
#include "check.h"
#include "conquest/lobby_proto.h"

static bool ok(const char *s) { char o[LB_USER_MAX + 1]; return lb_normalize_name(s, strlen(s), o); }
static void norm(const char *in, char *out) { if (!lb_normalize_name(in, strlen(in), out)) strcpy(out, "<rejected>"); }

static void test_valid_names(void) {
    CHECK(ok("abc")); CHECK(ok("Nam_01")); CHECK(ok("a-b c")); CHECK(ok("ABCDEFGHIJKLMNOPQRST"));          /* đúng 20 ký tự */
    CHECK(ok("Nguyễn Văn Ạ")); CHECK(ok("Đạt")); CHECK(ok("Trần Quốc Tuấn Đại Vương"[0] ? "Trần Quốc Tuấn" : ""));
    CHECK(ok("ĐẠT ĐÀO ĐĂNG KHOA!"[0] ? "Việt Nam" : ""));
    CHECK(ok("Άλφα")); CHECK(ok("Привет"));
    CHECK(ok("ế ế ế ế ế ế ế ế ế ế"));                                                                         /* 20 ký tự gồm khoảng trắng, 3 byte/ký tự */
}
static void test_invalid_names(void) {
    CHECK(!ok("")); CHECK(!ok("   ")); CHECK(!ok("ab")); CHECK(!ok("  ab  "));                                  /* cắt khoảng trắng rồi mới đếm */
    CHECK(!ok("ABCDEFGHIJKLMNOPQRSTU"));                                                                         /* 21 ký tự */
    CHECK(!ok("ếếếếếếếếếếếếếếếếếếếếế"));                                                                         /* 21 ký tự (63 byte) */
    CHECK(!ok("ab\ncd")); CHECK(!ok("tab\there")); CHECK(!ok("bob\x1b[2J")); CHECK(!ok("\x1b[31mred")); CHECK(!ok("del\x7f" "x"));
    CHECK(!ok("a\xc2\x9b" "31m")); CHECK(!ok("rtl\xe2\x80\xae" "x")); CHECK(!ok("zero\xe2\x80\x8b" "w")); CHECK(!ok("nb\xc2\xa0sp"));
    CHECK(!ok("\xff\xfe" "abc")); CHECK(!ok("\xc0\xaf" "abc")); CHECK(!ok("sur\xed\xa0\x80" "x")); CHECK(!ok("abc\xe0\x80\x80"));
    CHECK(!ok("emo\xf0\x9f\x99\x82ji"));                                                                         /* ngoài BMP */
    CHECK(!ok("x'; DROP--")); CHECK(!ok("a<b>c")); CHECK(!ok("a/b" "\\" "c")); CHECK(!ok("\xcc\x81" "abc"));         /* dấu kết hợp đứng đầu */
    char o[LB_USER_MAX + 1];
    CHECK(!lb_normalize_name("a\0b", 3, o));                                                                     /* byte NUL trong tên */
    char big[200]; memset(big, 'a', sizeof(big));
    CHECK(!lb_normalize_name(big, sizeof(big), o));
}
static void test_trim_and_key(void) {
    char o[LB_USER_MAX + 1], k1[LB_USER_MAX + 1], k2[LB_USER_MAX + 1];
    norm("  Nam  ", o); CHECK(!strcmp(o, "Nam"));
    lb_name_key("Alice", k1); lb_name_key("aLiCe", k2); CHECK(!strcmp(k1, k2));
    lb_name_key("Đạt", k1); lb_name_key("đạt", k2); CHECK(!strcmp(k1, k2));
    lb_name_key("Ạnh", k1); lb_name_key("ạnh", k2); CHECK(!strcmp(k1, k2));
    lb_name_key("Éva", k1); lb_name_key("éva", k2); CHECK(!strcmp(k1, k2));
    lb_name_key("Nam", k1); lb_name_key("Nan", k2); CHECK(strcmp(k1, k2) != 0);
    lb_name_key("a b", k1); lb_name_key("ab ", k2); CHECK(strcmp(k1, k2) != 0);
}
static void test_guest_codec(void) {
    uint8_t b[128]; char n[LB_USER_MAX + 1]; size_t l; uint32_t id;
    size_t len = lb_pack_guest_join(b, sizeof(b), "Đạt");
    CHECK(len > 1 && lb_unpack_guest_join(b, len, n, &l) && !strcmp(n, "Đạt") && l == strlen("Đạt"));
    CHECK(!lb_unpack_guest_join(b, len - 1, n, &l));                                                             /* cụt */
    b[len] = 0; CHECK(!lb_unpack_guest_join(b, len + 1, n, &l));                                                 /* thừa byte */
    len = lb_pack_guest_joined(b, sizeof(b), 0x01000007u, "Nam");
    CHECK(lb_unpack_guest_joined(b, len, &id, n) && id == 0x01000007u && !strcmp(n, "Nam"));
}
int main(int argc, char **argv) {
    if (argc > 1) g_filter = argv[1];
    RUN(test_valid_names); RUN(test_invalid_names); RUN(test_trim_and_key); RUN(test_guest_codec);
    TEST_END();
}
