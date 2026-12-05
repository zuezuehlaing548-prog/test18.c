/*
 * 자료구조(2) 과제 18: 해시 함수와 해시 테이블의 성능 비교
 * 사용법: ./hash_compare "dataset_id_ascending(100 sampled).csv"
 * (파일 이름을 안 쓰면 기본 이름을 사용함)
 *
 * CSV 형식 가정: 첫 줄은 제목(header), 첫 번째 열 = 학번, 두 번째 열 = 이름,
 * 나머지 열 = 과목 점수들, 마지막 열이 "총점"/"total"이면 그 값을 총점으로 사용.
 * 총점 열이 없으면 점수를 모두 더해서 총점으로 사용함.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_STU   1000
#define MAX_COL   16
#define LINE_LEN  2048
#define K_SEARCH  5000000L   /* 반복 검색 횟수 (두 방법 동일) */

typedef struct {
    long long id;
    char name[64];
    int ncol;                 /* 점수 열 개수 (총점 포함) */
    double val[MAX_COL];      /* 과목 점수 + 총점 */
} Student;

static Student stu[MAX_STU];
static int n = 0;
static char hdr[MAX_COL + 2][64];
static int hdr_n = 0;
static int has_total = 0;
static char scname[MAX_COL][64];   /* 점수 열 이름 (성별 열은 제외) */
static int scn = 0;

/* 성별 열은 점수가 아니므로 총점 계산과 출력에서 제외 */
static int is_gender(const char *h) {
    return strstr(h, "GENDER") || strstr(h, "Gender") || strstr(h, "gender") || strstr(h, "성별");
}

/* ---------------- CSV 읽기 ---------------- */
static int split(char *line, char *f[], int maxf) {
    int c = 0;
    char *p = line;
    f[c++] = p;
    while (*p && c < maxf) {
        if (*p == ',') { *p = '\0'; f[c++] = p + 1; }
        p++;
    }
    return c;
}

static void trim(char *s) {
    size_t L = strlen(s);
    while (L > 0 && (s[L-1] == '\n' || s[L-1] == '\r' || s[L-1] == ' ')) s[--L] = '\0';
}

static int load_csv(const char *path, int limit) {
    FILE *fp = fopen(path, "r");
    if (!fp) { printf("파일을 열 수 없습니다: %s\n", path); return 0; }
    char line[LINE_LEN];
    int first = 1;
    while (fgets(line, sizeof(line), fp) && n < limit) {
        trim(line);
        if (line[0] == '\0') continue;
        char *p = line;
        if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3; /* BOM */
        char *f[MAX_COL + 2];
        int c = split(p, f, MAX_COL + 2);
        if (first) {
            first = 0;
            /* 첫 줄이 숫자로 시작하면 header가 아님 */
            if (f[0][0] >= '0' && f[0][0] <= '9') {
                /* 데이터로 처리 */
            } else {
                hdr_n = c;
                for (int i = 0; i < c; i++) { strncpy(hdr[i], f[i], 63); hdr[i][63] = '\0'; }
                for (int i = 2; i < c && scn < MAX_COL; i++)
                    if (!is_gender(hdr[i])) { strncpy(scname[scn], hdr[i], 63); scname[scn][63] = '\0'; scn++; }
                const char *last = hdr[c-1];
                if (strstr(last, "총") || strstr(last, "total") || strstr(last, "Total") || strstr(last, "TOTAL"))
                    has_total = 1;
                continue;
            }
        }
        if (c < 2) continue;
        Student *s = &stu[n];
        s->id = atoll(f[0]);
        strncpy(s->name, f[1], 63); s->name[63] = '\0';
        s->ncol = 0;
        for (int i = 2; i < c && s->ncol < MAX_COL; i++) {
            if (hdr_n > i && is_gender(hdr[i])) continue;   /* 성별 열 건너뜀 */
            s->val[s->ncol++] = atof(f[i]);
        }
        if (!has_total) { /* 총점 열이 없으면 직접 계산 */
            double sum = 0;
            for (int i = 0; i < s->ncol; i++) sum += s->val[i];
            if (s->ncol < MAX_COL) s->val[s->ncol++] = sum;
        }
        n++;
    }
    fclose(fp);
    return n;
}

static void print_student(const Student *s) {
    printf("  학번: %lld, 이름: %s", s->id, s->name);
    for (int i = 0; i < s->ncol; i++) {
        if (i == s->ncol - 1) printf(", 총점: %.0f", s->val[i]);
        else printf(", %s: %.0f", (i < scn) ? scname[i] : "점수", s->val[i]);
    }
    printf("\n");
}

/* ---------------- 해시 함수 ---------------- */
/* 모든 함수는 0 ~ m-1 사이의 버킷 번호를 반환 */

/* 1) 제산법: H(id) = id mod m */
static int hash_division(long long id, int m) {
    return (int)(id % m);
}

/* 2) 중간 제곱법: id를 제곱 -> 문자열로 바꾸기 -> 가운데 4자리 -> mod m */
static int hash_midsquare(long long id, int m) {
    unsigned long long sq = (unsigned long long)id * (unsigned long long)id;
    char buf[32];
    sprintf(buf, "%llu", sq);
    int len = (int)strlen(buf);
    int take = 4;
    if (len < take) take = len;
    int start = (len - take) / 2;
    int mid = 0;
    for (int i = 0; i < take; i++) mid = mid * 10 + (buf[start + i] - '0');
    return mid % m;
}

/* 3) 폴딩법: id를 오른쪽부터 2자리씩 나누어 모두 더함 -> mod m */
static int hash_folding(long long id, int m) {
    long long sum = 0;
    long long t = id;
    while (t > 0) { sum += t % 100; t /= 100; }
    return (int)(sum % m);
}

typedef int (*HashFn)(long long, int);

/* ---------------- 해시 테이블 ---------------- */
typedef struct {
    int m, s, cap;
    int *slot;      /* 학생 배열의 인덱스, 비어 있으면 -1 */
} Table;

static void table_init(Table *t, int m, int s) {
    t->m = m; t->s = s; t->cap = m * s;
    t->slot = (int *)malloc(sizeof(int) * t->cap);
    for (int i = 0; i < t->cap; i++) t->slot[i] = -1;
}
static void table_free(Table *t) { free(t->slot); }

/* 삽입: 충돌 횟수와 탐사 길이를 계산해서 반환. 성공 시 1 */
static int table_insert(Table *t, HashFn h, int stu_idx, int *collisions, int *probe_len) {
    int b = h(stu[stu_idx].id, t->m);
    int pos = b * t->s;               /* 시작 버킷의 첫 슬롯 */
    int probe = 0, col = 0;
    for (int k = 0; k < t->cap; k++) {
        probe++;
        if (t->slot[pos] == -1) {
            t->slot[pos] = stu_idx;
            *collisions = col;
            *probe_len = probe;
            return 1;
        }
        col++;                         /* 다른 키가 있는 슬롯을 만남 */
        pos = (pos + 1) % t->cap;      /* 선형 조사, 끝이면 처음으로 */
    }
    *collisions = col; *probe_len = probe;
    return 0;                          /* 테이블이 가득 참 */
}

/* 검색: 삽입과 같은 탐사 순서. 찾으면 학생 인덱스, 없으면 -1 */
static int table_search(const Table *t, HashFn h, long long id) {
    int pos = h(id, t->m) * t->s;
    for (int k = 0; k < t->cap; k++) {
        int si = t->slot[pos];
        if (si == -1) return -1;       /* 빈 슬롯이면 없는 키 */
        if (stu[si].id == id) return si;
        pos = (pos + 1) % t->cap;
    }
    return -1;
}

/* 테이블 구성 후 총 충돌/최대 탐사 길이 측정 (같은 순서로 삽입) */
static void build_and_measure(Table *t, HashFn h, int m, int s, long *total_col, int *max_probe) {
    table_init(t, m, s);
    *total_col = 0; *max_probe = 0;
    for (int i = 0; i < n; i++) {
        int c, p;
        table_insert(t, h, i, &c, &p);
        *total_col += c;
        if (p > *max_probe) *max_probe = p;
    }
}

/* ---------------- 이진 탐색 ---------------- */
static long long *sorted_ids;
static int cmp_ll(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return (x > y) - (x < y);
}
static int binary_search(long long key) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (sorted_ids[mid] == key) return mid;
        if (sorted_ids[mid] < key) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

/* ---------------- 실험 ---------------- */
static void experiment1(void) {
    printf("[Experiment 1] Prime vs Non-Prime\n\n");
    printf("%-6s%-6s%-12s%s\n", "m", "s", "Capacity", "Collisions");
    printf("-----------------------------------\n");
    int ms[2] = {101, 100};
    for (int i = 0; i < 2; i++) {
        Table t; long col; int mp;
        build_and_measure(&t, hash_division, ms[i], 2, &col, &mp);
        printf("%-6d%-6d%-12d%ld\n", ms[i], 2, ms[i] * 2, col);
        table_free(&t);
    }
    printf("\n");
}

static void print_distribution(const char *name, HashFn h, int m) {
    int *cnt = (int *)calloc(m, sizeof(int));
    for (int i = 0; i < n; i++) cnt[h(stu[i].id, m)]++;
    int mx = 0, empty = 0;
    for (int b = 0; b < m; b++) { if (cnt[b] > mx) mx = cnt[b]; if (cnt[b] == 0) empty++; }
    printf("  <%s> bucket : key count (empty buckets = %d, max per bucket = %d)\n", name, empty, mx);
    for (int b = 0; b < m; b++) {
        printf("%3d:%-2d ", b, cnt[b]);
        if ((b + 1) % 10 == 0) printf("\n");
    }
    printf("\n");
    free(cnt);
}

static void experiment2(void) {
    const int m = 101, s = 2;
    printf("[Experiment 2] Hash Functions\n\n");
    printf("%-12s%-14s%s\n", "Method", "Collisions", "Max Probe Length");
    printf("--------------------------------------------\n");
    const char *names[3] = {"Division", "Mid-Square", "Folding"};
    HashFn fn[3] = {hash_division, hash_midsquare, hash_folding};
    for (int i = 0; i < 3; i++) {
        Table t; long col; int mp;
        build_and_measure(&t, fn[i], m, s, &col, &mp);
        printf("%-12s%-14ld%d\n", names[i], col, mp);
        table_free(&t);
    }
    printf("\n* Bucket key distribution\n");
    for (int i = 0; i < 3; i++) print_distribution(names[i], fn[i], m);
}

static void experiment3(void) {
    const int m = 101, s = 2;
    Table t; long col; int mp;
    build_and_measure(&t, hash_division, m, s, &col, &mp);   /* 구축 시간은 측정 제외 */

    sorted_ids = (long long *)malloc(sizeof(long long) * n);  /* 정렬 시간도 측정 제외 */
    for (int i = 0; i < n; i++) sorted_ids[i] = stu[i].id;
    qsort(sorted_ids, n, sizeof(long long), cmp_ll);

    srand((unsigned)time(NULL));
    long long key = stu[rand() % n].id;

    printf("[Experiment 3] Search Performance\n\n");
    printf("Selected ID : %lld\n", key);
    int found = table_search(&t, hash_division, key);
    if (found >= 0) print_student(&stu[found]);
    printf("\nSearches : %ld\n\n", K_SEARCH);

    volatile long sink = 0;   /* 컴파일러가 반복문을 지우지 못하게 함 */

    clock_t t0 = clock();
    for (long i = 0; i < K_SEARCH; i++) sink += table_search(&t, hash_division, key);
    clock_t t1 = clock();
    double hash_ms = (double)(t1 - t0) * 1000.0 / CLOCKS_PER_SEC;

    t0 = clock();
    for (long i = 0; i < K_SEARCH; i++) sink += binary_search(key);
    t1 = clock();
    double bin_ms = (double)(t1 - t0) * 1000.0 / CLOCKS_PER_SEC;

    printf("%-17s%-15s%s\n", "Method", "Total Time", "Average Time");
    printf("------------------------------------------------\n");
    char a[32], b[32];
    sprintf(a, "%.3f ms", hash_ms); sprintf(b, "%.2f ns", hash_ms * 1e6 / K_SEARCH);
    printf("%-17s%-15s%s\n", "Hash Search", a, b);
    sprintf(a, "%.3f ms", bin_ms); sprintf(b, "%.2f ns", bin_ms * 1e6 / K_SEARCH);
    printf("%-17s%-15s%s\n", "Binary Search", a, b);

    table_free(&t);
    free(sorted_ids);
}

int main(int argc, char *argv[]) {
    const char *path = (argc > 1) ? argv[1] : "dataset_id_ascending(100 sampled).csv";
    if (!load_csv(path, 100)) return 1;

    experiment1();
    experiment2();
    experiment3();
    return 0;
}
