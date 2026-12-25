#ifndef GX_FIXTURE_SNAPSHOT_QA_REDIRECT_H
#define GX_FIXTURE_SNAPSHOT_QA_REDIRECT_H

/* QA only. Include standard declarations first; rename only calls compiled
 * in the snapshot translation unit, never libc/sanitizer or QA internals. */
#include <stdio.h>
#include <stdlib.h>

void *gx_fs_qa_malloc(size_t n);
void gx_fs_qa_free(void *p);
FILE *gx_fs_qa_fopen(const char *name, const char *mode);
size_t gx_fs_qa_fread(void *p, size_t sz, size_t count, FILE *f);
int gx_fs_qa_ferror(FILE *f);
int gx_fs_qa_feof(FILE *f);
int gx_fs_qa_fclose(FILE *f);

#ifdef GX_FS_QA_REDIRECT
#undef malloc
#undef free
#undef fopen
#undef fread
#undef ferror
#undef feof
#undef fclose
#define malloc gx_fs_qa_malloc
#define free gx_fs_qa_free
#define fopen gx_fs_qa_fopen
#define fread gx_fs_qa_fread
#define ferror gx_fs_qa_ferror
#define feof gx_fs_qa_feof
#define fclose gx_fs_qa_fclose
#endif

#endif
