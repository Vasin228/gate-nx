#include "gx_fixture_snapshot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Translation-unit-scoped QA fault controls only. The production source has no hooks. */
#ifdef GX_FS_QA_REDIRECT
#error "Redirect only the snapshot translation unit, not the QA translation unit"
#endif
#include "qa_fixture_redirect.h"
typedef enum {
    EXACT, MAXIMUM, ONE, MISSING, SHORT_FILE, LONG_FILE, CONTENT,
    SHORT_REPORT, NO_EOF, READ_ERROR, CLOSE_ERROR, CLOSE_AFTER_CONTENT,
    ALLOC_ERROR, ARGUMENTS, OVERLAP
} mode_tst;
typedef struct {
    const char *name;
    mode_tst mode;
    size_t bytes;
    gx_fs_result result;
} case_t;
static const case_t cases[] = {
    {"exact", EXACT, 513u, GX_FS_SNAPSHOT_LOCAL_OK},
    {"maximum", MAXIMUM, GX_FS_MAX_BYTES, GX_FS_SNAPSHOT_LOCAL_OK},
    {"one", ONE, 1u, GX_FS_SNAPSHOT_LOCAL_OK},
    {"missing", MISSING, 513u, GX_FS_OPEN_REFUSED},
    {"short", SHORT_FILE, 513u, GX_FS_LENGTH_MISMATCH_LOCAL},
    {"empty", SHORT_FILE, 1u, GX_FS_LENGTH_MISMATCH_LOCAL},
    {"long", LONG_FILE, 513u, GX_FS_LENGTH_MISMATCH_LOCAL},
    {"maximum-long", LONG_FILE, GX_FS_MAX_BYTES, GX_FS_LENGTH_MISMATCH_LOCAL},
    {"content", CONTENT, 513u, GX_FS_CONTENT_MISMATCH_LOCAL},
    {"short-report", SHORT_REPORT, 513u, GX_FS_LENGTH_MISMATCH_LOCAL},
    {"no-eof", NO_EOF, 513u, GX_FS_EOF_UNVERIFIED_LOCAL},
    {"read-error", READ_ERROR, 513u, GX_FS_READ_ERROR_LOCAL},
    {"close-error", CLOSE_ERROR, 513u, GX_FS_CLOSE_UNVERIFIED},
    {"close-after-content", CLOSE_AFTER_CONTENT, 513u, GX_FS_CLOSE_UNVERIFIED},
    {"alloc-error", ALLOC_ERROR, 513u, GX_FS_NO_MEMORY},
    {"arguments", ARGUMENTS, 513u, GX_FS_INVALID_ARGUMENT},
    {"overlap", OVERLAP, 513u, GX_FS_SNAPSHOT_LOCAL_OK}
};
static const case_t *test;
static FILE *live_file;
static void *live_stage;
static unsigned allocations, frees, opens, reads, errors, eofs, closes;

#define CHECK(c) do { if (!(c)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); exit(1); \
} } while (0)

void *gx_fs_qa_malloc(size_t n)
{
    CHECK(test && !live_stage && allocations == 0u);
    CHECK(n == test->bytes + 1u);
    ++allocations;
    if (test->mode == ALLOC_ERROR)
        return NULL;
    live_stage = malloc(n);
    CHECK(live_stage != NULL);
    return live_stage;
}
void gx_fs_qa_free(void *p)
{
    CHECK(test && live_stage && p == live_stage && !live_file && frees == 0u);
    live_stage = NULL;
    ++frees;
    free(p);
}
FILE *gx_fs_qa_fopen(const char *name, const char *mode)
{
    CHECK(test && live_stage && !live_file && opens == 0u);
    CHECK(strcmp(name, GX_FS_FIXTURE_NAME) == 0 && strcmp(mode, "rb") == 0);
    ++opens;
    live_file = fopen(name, mode);
    CHECK((live_file == NULL) == (test->mode == MISSING));
    return live_file;
}
size_t gx_fs_qa_fread(void *p, size_t sz, size_t count, FILE *f)
{
    CHECK(test && live_file && f == live_file && reads == 0u);
    CHECK(p == live_stage && sz == 1u && count == test->bytes + 1u);
    ++reads;
    if (test->mode == SHORT_REPORT)
        return fread(p, sz, count - 2u, f);
    if (test->mode == NO_EOF)
        return fread(p, sz, count - 1u, f);
    return fread(p, sz, count, f);
}
int gx_fs_qa_ferror(FILE *f)
{
    CHECK(test && live_file && f == live_file && reads == 1u && errors == 0u);
    ++errors;
    int actual = ferror(f);
    CHECK(actual == 0);
    return test->mode == READ_ERROR ? 1 : actual;
}
int gx_fs_qa_feof(FILE *f)
{
    CHECK(test && live_file && f == live_file && reads == 1u && eofs == 0u);
    ++eofs;
    int actual = feof(f);
    if (test->mode == SHORT_REPORT || test->mode == NO_EOF || test->mode == LONG_FILE)
        CHECK(actual == 0);
    else
        CHECK(actual != 0);
    return actual;
}
int gx_fs_qa_fclose(FILE *f)
{
    CHECK(test && live_file && f == live_file && reads == 1u && closes == 0u);
    CHECK(errors == 1u && eofs == 1u);
    live_file = NULL; /* Do not inspect a disassociated FILE afterwards. */
    ++closes;
    CHECK(fclose(f) == 0);
    if (test->mode == CLOSE_ERROR || test->mode == CLOSE_AFTER_CONTENT)
        return EOF; /* Fault control: actual close just ran once. */
    return 0;
}

static unsigned char pattern(size_t i)
{
    return (unsigned char)(((i * 37u + (i >> 4u)) ^ 0xa5u) & 255u);
}
int main(int argc, char **argv)
{
    CHECK(argc == 2);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        if (strcmp(argv[1], cases[i].name) == 0)
            test = &cases[i];
    CHECK(test);
    /* Unrelated stdio queries must not enter snapshot operation counters.
     * This also ensures QA/sanitizer-runtime symbols are not globally wrapped. */
    CHECK(ferror(stderr) == 0 && feof(stderr) == 0);
    CHECK(errors == 0u && eofs == 0u);

    unsigned char expected[GX_FS_MAX_BYTES + 1u];
    unsigned char dst[GX_FS_MAX_BYTES + 2u];
    for (size_t i = 0; i < sizeof(expected); ++i)
        expected[i] = pattern(i);
    memset(dst, 0x6b, sizeof(dst));
    gx_fs_result actual;

    if (test->mode == ARGUMENTS) {
        CHECK(gx_fs_snapshot(NULL, test->bytes, dst, sizeof(dst)) == GX_FS_INVALID_ARGUMENT);
        CHECK(gx_fs_snapshot(expected, test->bytes, NULL, sizeof(dst)) == GX_FS_INVALID_ARGUMENT);
        CHECK(gx_fs_snapshot(expected, 0u, dst, sizeof(dst)) == GX_FS_INVALID_ARGUMENT);
        CHECK(gx_fs_snapshot(expected, GX_FS_MAX_BYTES + 1u, dst, sizeof(dst)) == GX_FS_INVALID_ARGUMENT);
        actual = gx_fs_snapshot(expected, test->bytes, dst, test->bytes - 1u);
    } else if (test->mode == OVERLAP) {
        /* Read/compare all expected bytes before changing overlapping output. */
        memcpy(dst, expected, test->bytes);
        actual = gx_fs_snapshot(dst, test->bytes, dst + 1u, sizeof(dst) - 1u);
    } else {
        actual = gx_fs_snapshot(expected, test->bytes, dst + 1u, sizeof(dst) - 1u);
    }
    CHECK(actual == test->result);
    for (size_t i = 0; i < sizeof(dst); ++i) {
        unsigned char want = 0x6b;
        if (actual == GX_FS_SNAPSHOT_LOCAL_OK && i >= 1u && i <= test->bytes)
            want = pattern(i - 1u);
        if (test->mode == OVERLAP && i == 0u)
            want = pattern(0u);
        CHECK(dst[i] == want);
    }
    CHECK(!live_file && !live_stage);
    const unsigned stage_calls = test->mode != ARGUMENTS;
    const unsigned open_calls = stage_calls && test->mode != ALLOC_ERROR;
    const unsigned stream_calls = open_calls && test->mode != MISSING;
    CHECK(allocations == stage_calls && frees == open_calls && opens == open_calls);
    CHECK(reads == stream_calls && errors == stream_calls && eofs == stream_calls &&
          closes == stream_calls);

    printf("PASS %s result=%u alloc=%u free=%u open=%u read=%u close=%u\n",
           test->name, (unsigned)actual, allocations, frees, opens, reads, closes);
    return 0;
}
